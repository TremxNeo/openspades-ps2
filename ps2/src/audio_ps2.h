// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <tamtypes.h>

#include <audsrv.h>

#include "assets.h"
#include "audio.h"

namespace ps2 {
	/**
	 * Plays sounds on the SPU2 through `audsrv`. All sounds are in the SPU2's own
	 * memory. Talking to the I/O processor takes a while, so a thread of its own
	 * does that.
	 */
	class Ps2Audio : public Audio {
	public:
		/** Starts the drivers and loads all sounds. False if there will be no sound. */
		bool Init(const Assets &assets);
		/** What `Init` could not do. */
		const char *GetError() const { return error; }

	protected:
		void Start(SoundId id, float gain, float pan, Way way) override;
		void SetEcho(const Echo &echo) override;

	private:
		enum { NumSounds = static_cast<int>(SoundId::Count), NumVoices = 24, QueueSize = 32 };

		struct Sound {
			audsrv_adpcm_t sample;
			/** From behind a wall. */
			audsrv_adpcm_t dullSample;
			bool loaded = false, dullLoaded = false;
			/** In bus clocks. */
			u64 length = 0;
			u64 lastStart = 0;
			float lastGain = 0.f;
		};
		struct Request {
			short sound;
			signed char volume, pan;
			Way way;
		};

		const char *error = "";
		bool running = false;
		Sound sounds[NumSounds];
		u64 voiceBusyUntil[NumVoices] = {};

		volatile Request queue[QueueSize];
		volatile int queueHead = 0, queueTail = 0;
		int queueSema = -1;

		/** Whether `echo.irx` is there. */
		bool hasEcho = false;
		/** What it should do next, in the form of an `EchoRequest`: size, then amount. */
		volatile u32 wantedEcho = 0, sentEcho = 0;

		static void ThreadMain(void *self);
		void RunThread();
		void PlayNow(const Request &request);
		bool LoadEcho();
		void SendEcho();
	};
} // namespace ps2
