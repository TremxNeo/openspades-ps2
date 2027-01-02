// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Console side: start-up, DualShock 2, and the main loop.

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

#include <debug.h>
#include <iopcontrol.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <malloc.h>
#include <osd_config.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <timer.h>
#include <unistd.h>

#include "app.h"
#include "assets.h"
#include "audio_ps2.h"
#include "button_icons.h"
#include "gfx_ps2.h"
#include "language.h"
#include "memory_card.h"
#include "network_ps2.h"
#include "pace.h"
#include "platform.h"
#include "settings.h"
#include "smoothing.h"
#include "ui.h"

extern "C" {
extern unsigned char map_vxl[];
extern unsigned int size_map_vxl;
extern unsigned char asset_pack[];
extern unsigned int size_asset_pack;
}

/** From enet_socket.c. */
extern "C" int Ps2TakeServerTime(unsigned *connection, u16 *server, u32 *own);

double ps2::GetSeconds() { return static_cast<double>(GetTimerSystemTime()) / kBUSCLK; }

std::size_t ps2::GetFreeMemory() {
	return static_cast<char *>(EndOfHeap()) - static_cast<char *>(sbrk(0)) + mallinfo().fordblks;
}

namespace {
	char padBuffer[256] __attribute__((aligned(64)));

	/** Shows a message on the TV and stops: better than a silent black screen. */
	[[noreturn]] void Fail(const char *what) {
		init_scr();
		scr_printf("\n\n  OpenSpades PS2 stopped:\n  %s\n", what);
		SleepThread();
		std::abort();
	}

	void StartIop() {
		// start the I/O processor afresh, whatever the loader left on it
		SifInitRpc(0);
		while (!SifIopReset("", 0)) {
		}
		while (!SifIopSync()) {
		}
		SifInitRpc(0);
		SifLoadFileInit();
		sbv_patch_enable_lmb();

		if (SifLoadModule("rom0:SIO2MAN", 0, nullptr) < 0 ||
		    SifLoadModule("rom0:PADMAN", 0, nullptr) < 0)
			Fail("could not load the controller drivers");
		padInit(0);
		if (!padPortOpen(0, 0, padBuffer))
			Fail("could not open controller port 1");
	}

	/** Never blocks, so the controller can be unplugged and plugged back in. */
	ps2::PadState ReadPad() {
		static bool analogRequested = false;
		ps2::PadState out;

		int state = padGetState(0, 0);
		if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1) {
			if (state == PAD_STATE_DISCONN) {
				analogRequested = false;
				out.connected = false;
			}
			return out;
		}
		if (!analogRequested) {
			padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
			analogRequested = true;
			return out;
		}

		struct padButtonStatus status;
		if (padRead(0, 0, &status) == 0)
			return out;
		out.buttons = 0xffffu ^ status.btns;
		if ((status.mode >> 4) == PAD_TYPE_DUALSHOCK) {
			auto axis = [](unsigned char v) { return (static_cast<int>(v) - 128) / 127.f; };
			out.lx = axis(status.ljoy_h);
			out.ly = axis(status.ljoy_v);
			out.rx = axis(status.rjoy_h);
			out.ry = axis(status.rjoy_v);
		}
		return out;
	}

	/**
	 * True if TRIANGLE is held as the game starts. 480p shows nothing over a
	 * composite cable, so this is the way back without being able to see.
	 */
	bool WantsInterlaced() {
		const u64 start = GetTimerSystemTime();
		// the controller needs a moment before it reports buttons
		while (GetTimerSystemTime() - start < static_cast<u64>(kBUSCLK) * 3 / 2) {
			const int state = padGetState(0, 0);
			if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1)
				continue;
			struct padButtonStatus status;
			if (padRead(0, 0, &status) == 0)
				continue;
			return ((0xffffu ^ status.btns) & PAD_TRIANGLE) != 0;
		}
		return false;
	}

	void ShowLoading(ps2::Ps2Gfx &gfx, bool progressive, const char *what) {
		using namespace ps2;
		const float center = ViewW * 0.5f;
		gfx.Begin();
		gfx.Rect(0, 0, ViewW, ViewH, RGBA(0, 0, 0));
		DrawTextCentered(gfx, center, 236.f, Tr(what), colors::Grey);
		DrawTextCentered(gfx, center, 272.f,
		                 Tr(progressive
		                      ? "Hold " ICON_TRIANGLE " at the start for interlaced video."
		                      : "Interlaced"),
		                 colors::Grey);
		gfx.End();
	}

	// next to uLaunchELF's settings
	constexpr const char *CardFolder = "SYS-CONF", *SettingsName = "OPENSPADES.CNF",
	                     *ServersName = "OPENSPADES.LST";

	/** From either memory card, or nothing. */
	std::string ReadFromCard(const char *name) {
		const std::string path = std::string(CardFolder) + "/" + name;
		std::string text(ps2::ServerList::MostText, ' ');
		for (int port = 0; port < 2; port++) {
			const int size = ps2::ReadCardFile(port, path.c_str(), &text[0], text.size());
			if (size > 0) {
				text.resize(size);
				return text;
			}
		}
		return "";
	}

	/** To the first card that takes it. Returns its slot, or 0. */
	int WriteToCard(const char *name, const std::string &text) {
		for (int port = 0; port < 2; port++)
			if (ps2::WriteCardFile(port, CardFolder, name, text.data(), text.size()))
				return port + 1;
		return 0;
	}

	std::string SaveSettings(const ps2::Settings &settings) {
		switch (WriteToCard(SettingsName, ps2::WriteSettings(settings))) {
			case 1: return "Saved to the memory card in slot 1.";
			case 2: return "Saved to the memory card in slot 2.";
			default: return "Nothing was saved. Is there a memory card with some space left?";
		}
	}

	/** Whether the graphics chip takes no time, which only happens in an emulator. */
	bool IsDrawingFree(ps2::Ps2Gfx &gfx) {
		using namespace ps2;
		// all pixels 24 times, which takes the real one about 3 ms
		gfx.Begin();
		for (int i = 0; i < 24; i++)
			gfx.Rect(0, 0, ViewW, ViewH, RGBA(0, 0, 0, 0x40));
		gfx.End();
		// the next frame waits for that one, and then knows how long it took
		gfx.Begin();
		gfx.Rect(0, 0, ViewW, ViewH, RGBA(0, 0, 0));
		gfx.End();
		return gfx.GetDrawTime() < 0.0005f;
	}
} // namespace

int main() {
	StartIop();
	const bool interlaced = WantsInterlaced();

	try {
		ps2::Settings settings;
		// The player may choose another one than that of the console.
		switch (configGetLanguage()) {
			case LANGUAGE_SPANISH: settings.language = ps2::Spanish; break;
			case LANGUAGE_PORTUGUESE: settings.language = ps2::Portuguese; break;
			default: break;
		}
		const std::string saved = ReadFromCard(SettingsName);
		ps2::ReadSettings(saved.data(), saved.size(), settings);
		ps2::SetLanguage(settings.language);
		if (interlaced)
			settings.video = ps2::Settings::Video::Interlaced480;
		const bool progressive = settings.video != ps2::Settings::Video::Interlaced480;

		const ps2::Assets assets(asset_pack, size_asset_pack);
		std::unique_ptr<ps2::Ps2Gfx> gfx(new ps2::Ps2Gfx(settings.video));
		gfx->Begin();
		gfx->SetSheet(assets);
		gfx->Rect(0, 0, ps2::ViewW, ps2::ViewH, ps2::RGBA(0, 0, 0));
		gfx->End();

		// for the usual view, and for the one through the sights
		ps2::SmoothingControl controls[2] = {{2, 4}, {4, ps2::Gfx::MaxSamples}};
		ps2::SmoothingControl *smoothing = &controls[0];
		const bool emulated = IsDrawingFree(*gfx);
		for (ps2::SmoothingControl &control : controls)
			control.SetEmulated(emulated);

		ShowLoading(*gfx, progressive, "Loading sounds...");
		std::unique_ptr<ps2::Ps2Audio> audio(new ps2::Ps2Audio());
		const bool sound = audio->Init(assets);
		// The network's threads have to come first, or it would never start. audsrv
		// changes this too, so it has to be after that.
		ChangeThreadPriority(GetThreadId(), 0x70);
		std::unique_ptr<ps2::Ps2Network> network(new ps2::Ps2Network());

		std::unique_ptr<ps2::App> app;
		ps2::App::Hooks hooks;
		hooks.redraw = [&] {
			gfx->Begin();
			app->Render(*gfx);
			gfx->End();
		};
		hooks.save = [&] { return SaveSettings(settings); };
		hooks.readServers = [] { return ReadFromCard(ServersName); };
		hooks.keepServers = [](const std::string &text) { WriteToCard(ServersName, text); };
		app.reset(new ps2::App(map_vxl, size_map_vxl, settings, assets, *audio, *network, hooks));
		app->Start();
		if (!sound || audio->GetError()[0])
			app->Tell(audio->GetError());

		ps2::Pace pace;
		ps2::Settings::Video shownVideo = settings.video;
		u64 last = GetTimerSystemTime();
		float elapsed = 1.f / 60.f;
		float second = 0.f;
		int frames = 0;

		for (;;) {
			const ps2::PadState pad = ReadPad();

			unsigned connection;
			u16 serverTime;
			u32 ownTime;
			if (Ps2TakeServerTime(&connection, &serverTime, &ownTime))
				pace.Add(connection, serverTime, ownTime);

			// As on the desktop, the game moves on by the time that has really passed,
			// or turning and walking would look uneven. Only long frames are split.
			const float time = pace.Advance(elapsed, static_cast<u32>(last / (kBUSCLK / 1000)), 0.1f);
			const int steps = static_cast<int>(time * 30.f) + 1;
			for (int i = 0; i < steps; i++)
				app->Update(time / steps, pad);

			const bool newMode = settings.video != shownVideo;
			if (newMode) {
				shownVideo = settings.video;
				gfx->SetVideo(shownVideo);
			}
			gfx->Begin();
			if (newMode) {
				gfx->SetSheet(assets);
				app->RefreshPictures();
			}
			const int wanted = ps2::Settings::Samples[settings.smoothing];
			gfx->SetSamples(wanted ? wanted : smoothing->GetSamples());
			app->Render(*gfx);
			gfx->End();

			const u64 now = GetTimerSystemTime();
			elapsed =
			  static_cast<float>(static_cast<u32>(now - last)) / static_cast<float>(kBUSCLK);
			last = now;
			app->SetBusy(elapsed - gfx->GetWaitTime());
			if (app->IsWorldShown())
				smoothing->Update(elapsed - gfx->GetWaitTime(), gfx->GetDrawTime(), elapsed,
				                  gfx->GetNumFaces(), pace.Get());
			if (smoothing != &controls[app->IsZoomed()]) {
				smoothing = &controls[app->IsZoomed()];
				smoothing->Resume();
			}

			frames++;
			second += elapsed;
			if (second >= 1.f) {
				app->SetSpeed(static_cast<int>(frames / (second * pace.Get()) + 0.5f),
				              smoothing->GetGameTime() * 1000.f, smoothing->GetDrawTime() * 1000.f,
				              gfx->GetSamples(), gfx->GetNumFaces());
				frames = 0;
				second = 0.f;
			}
		}
	} catch (const std::exception &e) {
		Fail(e.what());
	} catch (...) {
		Fail("unknown error");
	}
}
