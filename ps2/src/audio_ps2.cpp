// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "audio_ps2.h"

#include <algorithm>
#include <cstring>

#include <delaythread.h>
#include <kernel.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <timer.h>

#include "iop/echo/echo.h"

extern "C" {
extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;
extern unsigned char freesd_irx[];
extern unsigned int size_freesd_irx;
extern unsigned char echo_irx[];
extern unsigned int size_echo_irx;
}

namespace ps2 {
	namespace {
		constexpr int StackSize = 16 * 1024;
		char stack[StackSize] __attribute__((aligned(16)));
		/** More important than the game: it only ever works for a moment. */
		constexpr int ThreadPriority = 0x20;
		SifRpcClientData_t echoClient;
		EchoRequest echoRequest __attribute__((aligned(64)));
		/** Start of an `adpenc` file. */
		struct SampleHeader {
			char magic[4];
			u8 version, channels, loop, reserved;
			u32 pitch, samples;
		};
	} // namespace

	bool Ps2Audio::Init(const Assets &assets) {
		// the console's own driver, or a free one in its place
		int result = 0;
		if (SifLoadModule("rom0:LIBSD", 0, nullptr) < 0 &&
		    SifExecModuleBuffer(freesd_irx, size_freesd_irx, 0, nullptr, &result) < 0) {
			error = "No sound: the sound driver did not load";
			return false;
		}
		if (SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, nullptr, &result) < 0) {
			error = "No sound: audsrv did not load";
			return false;
		}
		if (audsrv_init() != 0 || audsrv_adpcm_init() != 0) {
			error = "No sound: audsrv did not start";
			return false;
		}
		audsrv_set_volume(MAX_VOLUME);

		int loaded = 0;
		for (int i = 0; i < NumSounds; i++) {
			const Assets::Blob blob = assets.GetSound(static_cast<SoundId>(i));
			SampleHeader header;
			std::memcpy(&header, blob.data, sizeof(header));
			Sound &s = sounds[i];
			s.loaded = audsrv_load_adpcm(&s.sample, const_cast<unsigned char *>(blob.data),
			                             static_cast<int>(blob.size)) == 0;
			loaded += s.loaded;
			// 28 samples in 16 bytes; a pitch of 4096 means 48 kHz
			const float seconds = static_cast<float>(blob.size) * (28.f / 16.f) /
			                      (static_cast<float>(header.pitch) * (48000.f / 4096.f));
			s.length = static_cast<u64>(static_cast<u32>(seconds * 1000.f) + 30) * (kBUSCLK / 1000);
		}
		// if the memory ends before these do, there are fewer of them
		for (int i = 0; i < NumSounds; i++) {
			const Assets::Blob blob = assets.GetDullSound(static_cast<SoundId>(i));
			sounds[i].dullLoaded =
			  blob.size > 0 && audsrv_load_adpcm(&sounds[i].dullSample,
			                                     const_cast<unsigned char *>(blob.data),
			                                     static_cast<int>(blob.size)) == 0;
		}
		if (loaded == 0) {
			error = "No sound: samples did not load";
			return false;
		}
		if (loaded < NumSounds)
			error = "Some sounds did not load";
		hasEcho = LoadEcho();

		ee_sema_t sema;
		std::memset(&sema, 0, sizeof(sema));
		sema.init_count = 0;
		sema.max_count = QueueSize;
		queueSema = CreateSema(&sema);

		ee_thread_t thread;
		std::memset(&thread, 0, sizeof(thread));
		thread.func = reinterpret_cast<void *>(&Ps2Audio::ThreadMain);
		thread.stack = stack;
		thread.stack_size = StackSize;
		thread.gp_reg = &_gp;
		thread.initial_priority = ThreadPriority;
		const int id = CreateThread(&thread);
		if (queueSema < 0 || id < 0 || StartThread(id, this) < 0) {
			error = "No sound: thread did not start";
			return false;
		}
		ChangeThreadPriority(GetThreadId(), ThreadPriority + 0x20);
		running = true;
		return true;
	}

	bool Ps2Audio::LoadEcho() {
		int result = 0;
		if (SifExecModuleBuffer(echo_irx, size_echo_irx, 0, nullptr, &result) < 0 || result == 1)
			return false;
		// its thread needs a moment to be ready
		for (int i = 0; i < 100; i++) {
			if (sceSifBindRpc(&echoClient, ECHO_RPC, 0) < 0)
				return false;
			if (echoClient.server)
				return true;
			DelayThread(2000);
		}
		return false;
	}

	void Ps2Audio::SetEcho(const Echo &echo) {
		if (!running || !hasEcho)
			return;
		const u32 wanted = static_cast<u32>(echo.size) << 16 |
		                   static_cast<u32>(std::max(0.f, std::min(echo.amount, 1.f)) * 32767.f);
		wantedEcho = wanted;
		if (wanted != sentEcho)
			SignalSema(queueSema);
	}

	void Ps2Audio::SendEcho() {
		const u32 wanted = wantedEcho;
		// It answers when the change is done, which takes too long to wait for. `SetEcho` asks
		// again until it has it.
		if (!hasEcho || wanted == sentEcho || sceSifCheckStatRpc(&echoClient))
			return;
		echoRequest.size = wanted >> 16;
		echoRequest.amount = wanted & 0xffff;
		if (sceSifCallRpc(&echoClient, 0, SIF_RPC_M_NOWAIT, &echoRequest, sizeof(echoRequest),
		                  &echoRequest, sizeof(echoRequest), nullptr, nullptr) >= 0)
			sentEcho = wanted;
	}

	void Ps2Audio::Start(SoundId id, float gain, float pan, Way way) {
		gain = std::min(gain, 1.f);
		if (!running || gain < MinGain)
			return;
		Sound &s = sounds[static_cast<int>(id)];
		if (!s.loaded)
			return;
		// The pellets of one shot land together: one impact sound says it all.
		const u64 now = GetTimerSystemTime();
		if (s.lastStart && now - s.lastStart < kBUSCLK / 25 && gain <= s.lastGain * 1.5f)
			return;
		s.lastStart = now;
		s.lastGain = gain;

		const int next = (queueHead + 1) % QueueSize;
		if (next == queueTail)
			return;
		queue[queueHead].sound = static_cast<short>(id);
		queue[queueHead].volume = static_cast<signed char>(gain * MAX_VOLUME + 0.5f);
		queue[queueHead].pan =
		  static_cast<signed char>(std::max(-1.f, std::min(pan, 1.f)) * 100.f);
		queue[queueHead].way = way;
		queueHead = next;
		SignalSema(queueSema);
	}

	void Ps2Audio::ThreadMain(void *self) { static_cast<Ps2Audio *>(self)->RunThread(); }

	void Ps2Audio::RunThread() {
		for (;;) {
			WaitSema(queueSema);
			while (queueTail != queueHead) {
				Request request;
				request.sound = queue[queueTail].sound;
				request.volume = queue[queueTail].volume;
				request.pan = queue[queueTail].pan;
				request.way = queue[queueTail].way;
				queueTail = (queueTail + 1) % QueueSize;
				PlayNow(request);
			}
			SendEcho();
		}
	}

	void Ps2Audio::PlayNow(const Request &request) {
		Sound &s = sounds[request.sound];
		const u64 now = GetTimerSystemTime();
		const bool plain = request.way == Way::Plain;
		int voice = -1, numFree = 0;
		for (int i = plain ? ECHO_VOICES : 0; i < (plain ? NumVoices : ECHO_VOICES); i++)
			if (voiceBusyUntil[i] <= now) {
				numFree++;
				if (voice < 0)
					voice = i;
			}
		// a playing voice cannot be taken over, so keep the last ones for what matters
		if (voice < 0 || (!plain && numFree <= 6 && request.volume < 40))
			return;
		audsrv_adpcm_set_volume_and_pan(voice, request.volume, request.pan);
		const bool dull = request.way == Way::Blocked && s.dullLoaded;
		if (audsrv_ch_play_adpcm(voice, dull ? &s.dullSample : &s.sample) >= 0)
			voiceBusyUntil[voice] = now + s.length;
	}
} // namespace ps2
