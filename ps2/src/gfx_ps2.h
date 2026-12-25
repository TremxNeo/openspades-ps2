// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <gsKit.h>

#include "assets.h"
#include "gfx.h"
#include "settings.h"

namespace ps2 {
	/**
	 * Draws with the Graphics Synthesizer. A frame's commands are collected in a
	 * packet, which the DMA controller feeds to the GS while the CPU works on the
	 * next frame.
	 */
	class Ps2Gfx : public Gfx {
	public:
		explicit Ps2Gfx(Settings::Video video);

		/** Changes the video mode. The sheet has to be set again afterwards. */
		void SetVideo(Settings::Video video);

		/** Has to come first, before anything but `Rect` is drawn. */
		void SetSheet(const Assets &assets);

		void Begin();
		/** Shows the frame at the next vertical blank after the GS has drawn it. */
		void End();

		/** Time that the last `End` had to wait for the GS and the TV. */
		float GetWaitTime() const { return waitTime; }

		void World(const uint32_t *pixels, int lines, const WorldVertex *vertices,
		           int count) override;
		void Spotlight(float x, float y, float radiusX, float radiusY, float strength) override;
		void Triangles(const SolidVertex *vertices, int count) override;
		void Rect(float x, float y, float w, float h, uint32_t color) override;
		void Image(float x, float y, float w, float h, float u, float v, float uw, float vh,
		           uint32_t color) override;
		void ImageQuad(const float (&xy)[8], float u, float v, float uw, float vh, uint32_t color,
		               bool additive) override;
		void Glow(float strength) override;
		void Trail(float strength) override;
		void Minimap(const uint16_t *pixels, bool changed, float x, float y) override;

	private:
		/** A picture in VRAM that can be drawn to and read from. */
		struct Buffer {
			/** In units of 8 KiB. */
			u32 page;
			/** In units of 64 pixels. */
			int stride;
			int width, height;
		};
		/** What the GS registers are set up for. */
		enum class State { None, Rect, Image, Other };

		enum { PacketSize = 640 * 1024 };

		GSGLOBAL *gs;
		/** VRAM addresses, in units of 256 bytes. */
		u32 worldBase, sheetBase, minimapBase, paletteBase;
		/** How many lines of the world picture there is room for. */
		int worldLinesLog2;
		/** Where the depth buffer is, in pages, and for how many lines of the picture. */
		u32 depthPage;
		int bandHeight;

		u64 *packets[2];
		int packetIndex = 0;
		u64 *cursor = nullptr, *limit = nullptr;
		u64 *dmaTag = nullptr, *gifTag = nullptr;
		State state = State::None;
		float waitTime = 0.f;
		int drawBuffer = 0;
		/** Lines of the TV picture for each line of the layout. */
		float scaleY = 1.f;

		void SetMode(Settings::Video video);
		bool HasRoom(int words) const { return cursor + words < limit; }
		/** Position in the layout to a register value. */
		u64 At(float x, float y, u32 z = 0) const;
		void OpenDma();
		void CloseDma();
		void Reference(const void *data, int quadwords);
		void SetRegisters(const u64 (*values)[2], int count);
		void SetState(State s);
		/** Continues or starts a list of two-corner shapes, and returns room for one. */
		u64 *AddSprite(State s, int words);
		void WorldPart(const uint32_t *pixels, int firstLine, int lines,
		               const WorldVertex *vertices, int count);
		Buffer GetFrame(int index) const {
			return {gs->ScreenBuffer[index] / 8192, gs->Width / 64, gs->Width, gs->Height};
		}
		/**
		 * Stretches one buffer over another. `alpha` (0x80 = 1) is how much of it to
		 * mix in, and the offsets are in texels of `from`.
		 */
		void Stretch(const Buffer &to, const Buffer &from, float offsetX, float offsetY,
		             u32 alpha);
		/** Draws to the picture of this frame again. */
		void ReturnToFrame();
		/** Prepares the part of the picture from line `y` for depth-tested triangles. */
		void StartBand(int y);
		void UploadImage(const void *data, u32 base, int bufferWidth, int format, int width,
		                 int height, int quadwords, bool copy);
	};
} // namespace ps2
