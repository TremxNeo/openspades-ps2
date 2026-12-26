// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <gsKit.h>

#include "assets.h"
#include "gfx.h"
#include "settings.h"

namespace ps2 {
	/**
	 * Draws with the Graphics Synthesizer and VU1. A frame's commands are collected in
	 * a packet, which the DMA controller feeds to VIF1 while the CPU works on the next
	 * frame. VIF1 hands blocks to VU1, which turns them into triangles for the GS, and
	 * everything else to the GS as it is.
	 */
	class Ps2Gfx : public Gfx {
	public:
		explicit Ps2Gfx(Settings::Video video);

		/** Changes the video mode. The sheet has to be set again afterwards. */
		void SetVideo(Settings::Video video);

		/** Has to come first, before anything but `Rect` is drawn. */
		void SetSheet(const Assets &assets);

		/** How many samples per pixel `Scene` takes. Some video modes only have 1. */
		void SetSamples(int n) { samples = n; }
		int GetSamples() const { return sampleBase ? samples : 1; }

		void Begin();
		/** Shows the frame at the next vertical blank after the GS has drawn it. */
		void End();

		/** Time that the last `End` had to wait for the GS and the TV. */
		float GetWaitTime() const { return waitTime; }
		/** Time that VU1 and the GS took for the frame before the last one, or less. */
		float GetDrawTime() const { return drawTime; }

		/** Faces of the map in the last `Scene`, which draws them for each sample. */
		int GetNumFaces() const { return numFaces; }

		void Scene(const BlockScene &scene, const Solids &solids) override;
		void Spotlight(const Spot &spot) override;
		void Shine(const SolidVertex *vertices, int count) override;
		/** Otherwise there is only depth for the last band of the picture. */
		bool CanHideLight() const override { return bandHeight >= gs->Height; }
		void Darken(const BlockScene &scene, const Spot *spot, const SolidVertex *vertices, int count,
		            const Solids &bright) override;
		void Held(const Solids &solids) override;
		void Outline(const Solids &solids) override;
		void Rect(float x, float y, float w, float h, uint32_t color) override;
		void Image(float x, float y, float w, float h, float u, float v, float uw, float vh,
		           uint32_t color) override;
		void ImageQuad(const float (&xy)[8], float u, float v, float uw, float vh, uint32_t color,
		               bool additive) override;
		void Glow(float strength) override;
		void Trail(float strength) override;
		void Picture(const uint32_t *pixels, int lines, const PictureVertex *vertices,
		             int count) override;
		void Minimap(const uint16_t *pixels, bool changed, float left, float top, float size, float x,
		             float y) override;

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

		enum { PacketSize = 768 * 1024 };

		GSGLOBAL *gs;
		/** VRAM addresses, in units of 256 bytes. */
		u32 sheetBase, minimapBase, paletteBase;
		/** Room for a second picture, or 0. */
		u32 sampleBase;
		/** Room for other things while nothing else needs it, and lines of `Picture` in it. */
		u32 spareBase;
		int spareLinesLog2;
		/** Where the depth buffer is, in pages, and for how many lines of the picture. */
		u32 depthPage;
		int bandHeight;
		int samples = 1;

		u64 *packets[2];
		int packetIndex = 0;
		u64 *cursor = nullptr, *limit = nullptr;
		u64 *dmaTag = nullptr, *gifTag = nullptr;
		State state = State::None;
		float waitTime = 0.f, drawTime = 0.f;
		int numFaces = 0;
		/** Pixels for something as large as its distance, for the camera of the last `Scene`. */
		float sceneScaleX = 1.f, sceneScaleY = 1.f;
		u32 drawStart = 0;
		int drawBuffer = 0;
		/** Lines of the TV picture for each line of the layout. */
		float scaleY = 1.f;

		void SetMode(Settings::Video video);
		/** Prepares to add the picture to itself. Its alpha stays as it is until `ReturnToFrame`. */
		void ReadFrame(u64 test, u64 blend, u64 prim);
		/** Texture coordinates for `ReadFrame`, or if the texture starts at this line of it. */
		u64 FrameTexel(float x, float y, int firstLine = 0) const;
		/** The light for `Spotlight` and `Darken`, when all is set up. */
		void AddSpot(const Spot &spot, bool night, int firstLine);
		bool HasRoom(int words) const { return cursor + words < limit; }
		/** Position in the layout to a register value. */
		u64 At(float x, float y, u32 z = 0) const;
		/** Starts a block of data for the GS. */
		void OpenDma();
		void CloseDma();
		/** Continues with data that is somewhere else. */
		void Reference(const void *data, int quadwords);
		/** A DMA tag, with two commands for VIF1. */
		void Tag(u64 id, int quadwords, const void *address, u32 first, u32 second);
		void SetRegisters(const u64 (*values)[2], int count);
		void SetState(State s);
		/** Continues or starts a list of two-corner shapes, and returns room for one. */
		u64 *AddSprite(State s, int words);
		void SendProgram();
		/** The parts of the map between two rows of the picture, as a DMA subroutine. */
		void Blocks(const BlockScene &scene, float top, float bottom);
		/** A list of plain triangles. */
		void List(const SolidVertex *vertices, int count);
		void Dots(const Dot *dots, int count, const BlockScene &scene);
		void Bricks(const Brick *bricks, int count, const BlockScene &scene);
		void Water(const BlockScene &scene);
		void Blades(const BlockScene &scene);
		/**
		 * Makes a list to call. It starts and ends with a DMA tag of its own. Water and grass come
		 * with the dots and bricks if there is a `scene`.
		 * @param mixed is false if the alpha of triangles is not for mixing them.
		 */
		const void *AddSolids(const Solids &solids, const BlockScene *scene, bool mixed = true);
		void Models(const Solids &solids);
		/**
		 * From camera space to VU1's numbers, which are still to be divided by the last one.
		 * `depth` is for whatever does not depend on the distance.
		 */
		void Project(float right, float down, float ahead, float depth, float *out) const;
		void PicturePart(const uint32_t *pixels, int firstLine, int lines,
		                 const PictureVertex *vertices, int count);
		Buffer GetFrame(int index) const {
			return {gs->ScreenBuffer[index] / 8192, gs->Width / 64, gs->Width, gs->Height};
		}
		/**
		 * Stretches one buffer over another. `mix` (0x80 = 1) is how much of it to mix
		 * in, and the offsets are in texels of `from`. Its alpha is copied.
		 */
		void Stretch(const Buffer &to, const Buffer &from, float offsetX, float offsetY,
		             u32 mix);
		/** Draws to the picture of this frame again. */
		void ReturnToFrame();
		/** Prepares the part of the picture from line `y` for depth-tested triangles. */
		void StartBand(int y);
		void UploadImage(const void *data, u32 base, int bufferWidth, int format, int width,
		                 int height, int quadwords, bool copy);
	};
} // namespace ps2
