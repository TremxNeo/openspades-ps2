// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Console side: start-up, DualShock 2, and putting the frame on the TV.

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <malloc.h>

#include <debug.h>
#include <iopcontrol.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <timer.h>

#include <dmaKit.h>
#include <gsKit.h>

#include "game.h"
#include "hud.h"

extern "C" {
extern unsigned char map_vxl[];
extern unsigned int size_map_vxl;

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

	struct Video {
		GSGLOBAL *gs;
		GSTEXTURE frame;

		Video(uint32_t *pixels, bool progressive) {
			gs = gsKit_init_global(); // NTSC or PAL, following the console
			if (progressive) {
				// 480p, for component cables (60 Hz on NTSC and PAL consoles alike)
				gs->Mode = GS_MODE_DTV_480P;
				gs->Interlace = GS_NONINTERLACED;
				gs->Field = GS_FRAME;
				gs->Width = 640;
				gs->Height = 448;
			}

			dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF,
			            D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
			dmaKit_chan_init(DMA_CHANNEL_GIF);

			gs->PSM = GS_PSM_CT32;
			gs->ZBuffering = GS_SETTING_OFF;
			gs->DoubleBuffering = GS_SETTING_ON;
			gsKit_init_screen(gs);
			gsKit_mode_switch(gs, GS_ONESHOT);

			// the frame is stored column by column, so the texture is on its side
			frame = GSTEXTURE();
			frame.Width = ps2::ScreenH;
			frame.Height = ps2::ScreenW;
			frame.PSM = GS_PSM_CT32;
			frame.Filter = GS_FILTER_NEAREST;
			frame.Mem = reinterpret_cast<u32 *>(pixels);
			frame.Vram = gsKit_vram_alloc(
			  gs, gsKit_texture_size(frame.Width, frame.Height, frame.PSM),
			  GSKIT_ALLOC_USERBUFFER);
			if (frame.Vram == GSKIT_ALLOC_ERROR)
				Fail("out of video memory");
		}

		void Present() {
			SyncDCache(frame.Mem,
			           reinterpret_cast<uint8_t *>(frame.Mem) +
			             ps2::FrameSize * sizeof(uint32_t));
			gsKit_texture_upload(gs, &frame);

			const float w = static_cast<float>(gs->Width), h = static_cast<float>(gs->Height);
			const float u = static_cast<float>(ps2::ScreenH), v = static_cast<float>(ps2::ScreenW);
			// swapping u and v turns the picture upright
			gsKit_prim_quad_texture(gs, &frame, 0.f, 0.f, 0.f, 0.f, // top left
			                        w, 0.f, 0.f, v,                 // top right
			                        0.f, h, u, 0.f,                 // bottom left
			                        w, h, u, v,                     // bottom right
			                        1, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
			gsKit_queue_exec(gs);
			gsKit_sync_flip(gs);
		}
	};

	void ShowLoading(uint32_t *pixels, Video &video, bool progressive) {
		for (int i = 0; i < ps2::FrameSize; i++)
			pixels[i] = ps2::RGB(0, 0, 0);
		const char *text = "LOADING OPENSPADES MAP...";
		ps2::DrawText(pixels, (ps2::ScreenW - ps2::TextWidth(text)) / 2, ps2::ScreenH / 2, text,
		              ps2::RGB(255, 255, 255));
		const char *mode = progressive ? "480P - HOLD TRIANGLE AT START FOR INTERLACED"
		                               : "INTERLACED";
		ps2::DrawText(pixels, (ps2::ScreenW - ps2::TextWidth(mode)) / 2, ps2::ScreenH / 2 + 16,
		              mode, ps2::RGB(160, 160, 160));
		// twice, so both display buffers hold the message
		video.Present();
		video.Present();
	}
} // namespace

int main() {
	StartIop();

	uint32_t *pixels =
	  static_cast<uint32_t *>(memalign(128, ps2::FrameSize * sizeof(uint32_t)));
	if (!pixels)
		Fail("out of memory");

	const bool progressive = !WantsInterlaced();
	Video video(pixels, progressive);
	ShowLoading(pixels, video, progressive);

	try {
		ps2::Game game(map_vxl, size_map_vxl);

		const float tick = 1.f / 60.f;
		u64 last = GetTimerSystemTime();
		float pending = tick;
		float second = 0.f;
		int frames = 0;

		for (;;) {
			const ps2::PadState pad = ReadPad();

			// step the game in fixed 1/60 s slices, however long drawing took
			for (int i = 0; i < 6 && pending >= tick * 0.5f; i++) {
				game.Update(tick, pad);
				pending -= tick;
			}
			if (pending > tick)
				pending = 0.f; // too far behind: drop the backlog

			game.Render(pixels);
			video.Present();

			const u64 now = GetTimerSystemTime();
			const float elapsed =
			  static_cast<float>(static_cast<u32>(now - last)) / static_cast<float>(kBUSCLK);
			last = now;
			pending += elapsed;

			frames++;
			second += elapsed;
			if (second >= 1.f) {
				game.SetFramesPerSecond(static_cast<int>(frames / second + 0.5f));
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
