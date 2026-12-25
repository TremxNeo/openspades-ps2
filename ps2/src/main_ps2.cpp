// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Console side: start-up, DualShock 2, and the main loop.

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>

#include <debug.h>
#include <iopcontrol.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <timer.h>

#include "assets.h"
#include "audio_ps2.h"
#include "game.h"
#include "gfx_ps2.h"
#include "hud.h"
#include "platform.h"

extern "C" {
extern unsigned char map_vxl[];
extern unsigned int size_map_vxl;
extern unsigned char asset_pack[];
extern unsigned int size_asset_pack;

// The EE toolchain has no libatomic. Only one thread runs game code.
unsigned int __atomic_fetch_add_4(volatile void *p, unsigned int v, int) {
	volatile unsigned int *q = static_cast<volatile unsigned int *>(p);
	unsigned int old = *q;
	*q = old + v;
	return old;
}
unsigned int __atomic_fetch_sub_4(volatile void *p, unsigned int v, int) {
	volatile unsigned int *q = static_cast<volatile unsigned int *>(p);
	unsigned int old = *q;
	*q = old - v;
	return old;
}
}

double ps2::GetSeconds() { return static_cast<double>(GetTimerSystemTime()) / kBUSCLK; }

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
		const uint32_t white = ps2::RGBA(128, 128, 128), grey = ps2::RGBA(80, 80, 80);
		const char *mode = progressive ? "480p. Hold Triangle at the start for interlaced."
		                               : "Interlaced";
		gfx.Begin();
		gfx.Rect(0, 0, ps2::ViewW, ps2::ViewH, ps2::RGBA(0, 0, 0));
		ps2::DrawText(gfx, (ps2::ViewW - ps2::TextWidth("OpenSpades")) / 2, ps2::ViewH * 0.4f,
		              "OpenSpades", white);
		ps2::DrawText(gfx, (ps2::ViewW - ps2::TextWidth(what)) / 2, ps2::ViewH * 0.4f + 24.f, what,
		              grey);
		ps2::DrawText(gfx, (ps2::ViewW - ps2::TextWidth(mode)) / 2, ps2::ViewH * 0.4f + 60.f, mode,
		              grey);
		gfx.End();
	}

	/**
	 * Decides how smooth edges can be, so that the game keeps up with the TV's 60
	 * pictures a second where it can.
	 */
	class SmoothingControl {
	public:
		int GetSamples() const { return samples; }
		float GetGameTime() const { return game; }
		float GetDrawTime() const { return draw; }
		/** Times of the last frame, without waiting for the TV. */
		void Update(float gameTime, float drawTime, float elapsed) {
			game += (gameTime - game) * 0.1f;
			draw += (drawTime - draw) * 0.1f;
			sinceChange += elapsed;
			if (sinceChange < 1.f)
				return;
			// how long it takes with one sample more
			const float more = draw * (samples + 1.2f) / (samples + 0.2f);
			if (draw > 0.0160f && samples > 1)
				Change(samples - 1);
			else if (more < 0.0145f && samples < 4 && sinceChange > wait)
				Change(samples + 1);
		}

	private:
		int samples = 2;
		float game = 0.f, draw = 0.012f, sinceChange = 0.f;
		/** Until the next try with more. It grows if it does not work out. */
		float wait = 2.f;

		void Change(int n) {
			if (n < samples)
				wait = std::min(wait * 2.f, 60.f);
			samples = n;
			sinceChange = 0.f;
		}
	};
} // namespace

int main() {
	StartIop();
	const bool progressive = !WantsInterlaced();
	const ps2::Settings::Video video = progressive ? ps2::Settings::Video::Progressive480
	                                               : ps2::Settings::Video::Interlaced480;

	try {
		const ps2::Assets assets(asset_pack, size_asset_pack);
		std::unique_ptr<ps2::Ps2Gfx> gfx(new ps2::Ps2Gfx(video));
		gfx->Begin();
		gfx->SetSheet(assets);
		gfx->Rect(0, 0, ps2::ViewW, ps2::ViewH, ps2::RGBA(0, 0, 0));
		gfx->End();

		ShowLoading(*gfx, progressive, "Loading sounds...");
		std::unique_ptr<ps2::Ps2Audio> audio(new ps2::Ps2Audio());
		const bool sound = audio->Init(assets);

		ShowLoading(*gfx, progressive, "Loading the map...");
		std::unique_ptr<ps2::Game> game(new ps2::Game(map_vxl, size_map_vxl, assets, *audio));
		if (!sound || audio->GetError()[0])
			game->ShowNotice(audio->GetError());

		game->GetSettings().video = video;

		SmoothingControl smoothing;
		ps2::Settings::Video shownVideo = video;
		u64 last = GetTimerSystemTime();
		float elapsed = 1.f / 60.f;
		float second = 0.f;
		int frames = 0;

		for (;;) {
			const ps2::PadState pad = ReadPad();

			// As on the desktop, the game moves on by the time that has really passed,
			// or turning and walking would look uneven. Only long frames are split.
			const float time = std::min(elapsed, 0.1f);
			const int steps = static_cast<int>(time * 30.f) + 1;
			for (int i = 0; i < steps; i++)
				game->Update(time / steps, pad);

			const bool newMode = game->GetSettings().video != shownVideo;
			if (newMode) {
				shownVideo = game->GetSettings().video;
				gfx->SetVideo(shownVideo);
			}
			gfx->Begin();
			if (newMode) {
				gfx->SetSheet(assets);
				game->RefreshPictures();
			}
			const int wanted = ps2::Settings::Samples[game->GetSettings().smoothing];
			gfx->SetSamples(wanted ? wanted : smoothing.GetSamples());
			game->Render(*gfx);
			gfx->End();

			const u64 now = GetTimerSystemTime();
			elapsed =
			  static_cast<float>(static_cast<u32>(now - last)) / static_cast<float>(kBUSCLK);
			last = now;
			if (game->IsWorldShown())
				smoothing.Update(elapsed - gfx->GetWaitTime(), gfx->GetDrawTime(), elapsed);

			frames++;
			second += elapsed;
			if (second >= 1.f) {
				game->SetSpeed(static_cast<int>(frames / second + 0.5f),
				               smoothing.GetGameTime() * 1000.f,
				               smoothing.GetDrawTime() * 1000.f, gfx->GetSamples());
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
