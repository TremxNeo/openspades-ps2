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
	 * Decides how many lines of the world to draw, so that the game keeps up with
	 * the TV's 60 pictures a second where it can.
	 */
	class DetailControl {
	public:
		int Get() const { return static_cast<int>(detail) & ~7; }
		float GetAverageTime() const { return average; }
		/** `busy` is the time the last frame took, without waiting for the TV. */
		void Update(float busy) {
			// leave a little for the frames that take longer
			const float target = 0.0150f;
			average += (busy - average) * 0.1f;
			const float wanted = detail * target / std::max(average, 0.004f);
			// sharpen slowly, or the picture would shimmer
			detail += (wanted - detail) * (wanted < detail ? 0.08f : 0.01f);
			detail = std::max(MinDetail, std::min(detail, MaxDetail));
		}

	private:
		static constexpr float MinDetail = 224.f, MaxDetail = 384.f;
		float detail = 320.f, average = 0.015f;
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

		DetailControl detail;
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
			game->Render(*gfx, detail.Get());
			gfx->End();

			const u64 now = GetTimerSystemTime();
			elapsed =
			  static_cast<float>(static_cast<u32>(now - last)) / static_cast<float>(kBUSCLK);
			last = now;
			if (game->IsWorldShown())
				detail.Update(elapsed - gfx->GetWaitTime());

			frames++;
			second += elapsed;
			if (second >= 1.f) {
				game->SetSpeed(static_cast<int>(frames / second + 0.5f),
				               detail.GetAverageTime() * 1000.f);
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
