// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <string>
#include <vector>

#include "../src/gfx.h"

namespace ps2 {
	/** Draws what the GS would draw, into memory. Slow and simple. */
	class HostGfx : public Gfx {
	public:
		enum { Width = 640, Height = 448 };

		HostGfx();
		/** Starts a new frame. */
		void Clear();
		/** The picture sheet: 32-bit colour in GS order, alpha 0..0x80. */
		void SetSheet(std::vector<uint32_t> pixels, int width, int height);

		void Scene(const BlockScene &scene, const Solids &solids) override;
		void Spotlight(const Spot &spot) override;
		void Shine(const SolidVertex *vertices, int count) override;
		bool CanHideLight() const override { return hidesLight; }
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

		/** As in 480p. */
		bool hidesLight = true;
		/** Samples per pixel for `Scene`. */
		int samples = 1;
		/** Faces that nobody drew: too close, but in a batch that does not say so. */
		int missingFaces = 0;
		/** Counts what is wrong with the map in `Scene`, without drawing it. */
		bool onlyCheck = false;
		/** Batches that the DMA controller and VIF1 cannot take, see `BlockBatch`. */
		int wrongPairs = 0;
		/** Models that are too close or too far beside the picture for VU1. */
		int wrongModels = 0;
		/** How many faces of the map were sent, and of models, for all samples together. */
		long faces = 0, modelFaces = 0, shadowFaces = 0;

		/** How many of them the last `Scene` showed. */
		int dots = 0, bricks = 0, waterCorners = 0, blades = 0;

		uint32_t At(int x, int y) const { return color[y * Width + x]; }
		float DepthAt(int x, int y) const { return depth[y * Width + x]; }
		bool Save(const std::string &path) const;

	private:
		std::vector<uint32_t> color, previous;
		std::vector<float> depth;
		std::vector<uint32_t> sheet;
		int sheetWidth = 0, sheetHeight = 0;
		Camera lastCam;

		void Blend(int x, int y, uint32_t c, bool additive);
		void Batch(const BlockScene &scene, const BlockBatch &batch, float shiftX, float shiftY);
		void Solid(const SolidVertex *vertices, int count, float shiftX, float shiftY,
		           bool replace, bool smooth = false);
		void Blades(const BlockScene &scene, float shiftX, float shiftY);
		void Water(const BlockScene &scene, float shiftX, float shiftY);
		void Dots(const BlockScene &scene, const Solids &solids, float shiftX, float shiftY);
		void Bricks(const BlockScene &scene, const Solids &solids, float shiftX, float shiftY);
		void Models(const Camera &cam, const Solids &solids, float shiftX, float shiftY);
		/** Models have an alpha of their own, as at night. */
		bool ownAlpha = false;
		/** What `Darken` adds goes on top of the picture, but only once for each pixel. */
		bool adding = false;
		std::vector<bool> added;
		void Add(int x, int y, float z, uint32_t c);
		static float GetSpot(const Spot &spot, int x, int y, bool night);
	};
} // namespace ps2
