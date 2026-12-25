// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What the game needs from the graphics hardware. `gfx_ps2.cpp` does it with the
// GS; `host/gfx_host.cpp` does the same in software so that pictures can be
// checked on a PC. Coordinates are pixels of the 640x448 picture.
#pragma once

#include <cstdint>

#include "camera.h"

namespace ps2 {
	/** Colour in GS order. Alpha 0x80 is opaque. */
	constexpr uint32_t RGBA(uint32_t r, uint32_t g, uint32_t b, uint32_t a = 0x80) {
		return (a << 24) | (b << 16) | (g << 8) | r;
	}

	/** A corner of the world picture: position, 1/depth, and texel position. */
	struct WorldVertex {
		float x, y, q;
		float u, v;
	};

	/** A corner of a plain triangle. `depth` is 0 (far) to 1 (near). */
	struct SolidVertex {
		float x, y, depth;
		uint32_t color;
	};

	class Gfx {
	public:
		virtual ~Gfx() {}

		/**
		 * Makes rectangles and pictures narrower, towards `anchor`, so that they keep
		 * their shape when the TV stretches the picture. Everything else is not
		 * affected.
		 */
		void SetSqueeze(float scale, float anchor) {
			squeeze = scale;
			squeezeOffset = anchor - anchor * scale;
		}

		/**
		 * Draws the world: triangles textured, with perspective correction, from
		 * `pixels`, which is 256 texels wide and `lines` high. The pixels must stay
		 * as they are until the next frame is complete. Their alpha is for
		 * `Spotlight`. It is best to have triangles
		 * with the same lines together, and no triangle may use more than 128 lines.
		 */
		virtual void World(const uint32_t *pixels, int lines, const WorldVertex *vertices,
		                   int count) = 0;

		/**
		 * Makes a round part of the world brighter: by the alpha of its pixels, and
		 * less towards the edge. Has to come right after `World`. The light reaches
		 * `radiusX` and `radiusY` far, but most of it is in the middle third.
		 */
		virtual void Spotlight(float x, float y, float radiusX, float radiusY,
		                       float strength) = 0;

		/**
		 * Triangles, three vertices each. The depth decides between those of one call;
		 * whatever is drawn next appears in front of them.
		 */
		virtual void Triangles(const SolidVertex *vertices, int count) = 0;

		virtual void Rect(float x, float y, float w, float h, uint32_t color) = 0;
		/** Part of the picture sheet (see `assets.h`), multiplied by `color` (0x80 = 1). */
		virtual void Image(float x, float y, float w, float h, float u, float v, float uw,
		                   float vh, uint32_t color) = 0;
		/** The same with free corners: top left, top right, bottom left, bottom right. */
		virtual void ImageQuad(const float (&xy)[8], float u, float v, float uw, float vh,
		                       uint32_t color, bool additive) = 0;
		/**
		 * Lets bright parts of the picture so far shine over their surroundings: mixes
		 * it with a very blurred copy, of which there is `strength` (0 to 1).
		 */
		virtual void Glow(float strength) = 0;
		/** Mixes `strength` of the last frame into this one. */
		virtual void Trail(float strength) = 0;
		/** The minimap window, `MinimapSize` pixels square. */
		virtual void Minimap(const uint16_t *pixels, bool changed, float x, float y) = 0;

	protected:
		/** Brightness of `Gfx/Spotlight.jpg`, from the centre to the edge. */
		struct SpotlightRing {
			float radius, brightness;
		};
		enum { NumSpotlightRings = 7 };
		static constexpr SpotlightRing SpotlightRings[NumSpotlightRings] = {
		  {0.f, 1.f},   {.24f, .97f}, {.29f, .8f}, {.34f, .3f},
		  {.42f, .2f}, {.62f, .08f}, {.92f, 0.f}};
		/** Its colour, as in ClientPlayer::AddToSceneFirstPersonView. */
		static constexpr float SpotlightColor[3] = {1.f, .6f, .4f};

		float squeeze = 1.f, squeezeOffset = 0.f;
		float Squeezed(float x) const { return x * squeeze + squeezeOffset; }
	};

	/** For `Gfx::SetSqueeze`, on 16:9 screens. */
	constexpr float WideSqueeze = 0.75f;

	constexpr int MinimapSize = 128;
} // namespace ps2
