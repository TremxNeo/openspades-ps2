// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What the game needs from the graphics hardware. `gfx_ps2.cpp` does it with the
// GS; `host/gfx_host.cpp` does the same in software so that pictures can be
// checked on a PC. Coordinates are pixels of the 640x448 picture.
#pragma once

#include <cstdint>

#include "atmosphere.h"
#include "camera.h"

namespace ps2 {
	/** Colour in GS order. Alpha 0x80 is opaque. */
	constexpr uint32_t RGBA(uint32_t r, uint32_t g, uint32_t b, uint32_t a = 0x80) {
		return (a << 24) | (b << 16) | (g << 8) | r;
	}

	/** A corner of a picture that fills more than the sheet has room for. */
	struct PictureVertex {
		float x, y;
		float u, v;
	};

	/** A corner of a plain triangle. `depth` is 0 (far) to 1 (near). */
	struct SolidVertex {
		float x, y, depth;
		uint32_t color;
	};

	/** The depth of something in the world is this divided by its distance, at most 1. */
	constexpr float WorldDepth = 0.5f;

	/** Where a block face looks. Water is the top of the lowest block. */
	enum class BlockSide : uint8_t { West, East, North, South, Top, Bottom, Water };
	constexpr int NumBlockSides = 7;

	/** A face of a block, just as VU1 takes it. */
	struct BlockFace {
		/** The block's place in its chunk. */
		uint8_t x, y, z;
		/** Water: which of `BlockScene::waves` it moves with. Others: a `FaceSize`. */
		uint8_t kind;
		/** Without the fog. */
		uint8_t r, g, b, glow;
	};

	/**
	 * Blocks next to each other that look the same share a face. This is how large it is:
	 * a number for each size that there is, first those of faces that look along x, then
	 * along y, then up or down.
	 */
	struct FaceSize {
		enum {
			NumSizes = 64,
			/** Blocks along the ground, and blocks up. */
			MostAlong = 3,
			MostUp = 8,
			/** In both directions for floors and ceilings. */
			MostFlat = 4,
			AlongY = MostAlong * MostUp,
			Flat = AlongY * 2
		};
		static_assert(Flat + MostFlat * MostFlat == NumSizes, "sizes without a number");

		/** What to add to the number of a single block for one more in some direction. */
		enum { OneUp = 1, OneAlong = MostUp, OneFlatY = 1, OneFlatX = MostFlat };

		/** The number for a single block. */
		static constexpr int Single(BlockSide side) {
			return side <= BlockSide::East ? 0 : side <= BlockSide::South ? +AlongY : +Flat;
		}
		/** How much larger than a single block it is. */
		struct Extra {
			int x, y, z;
		};
		static constexpr Extra More(int size) {
			return size < AlongY ? Extra{0, size / OneAlong, size % OneAlong}
			       : size < Flat ? Extra{(size - AlongY) / OneAlong, 0, (size - AlongY) % OneAlong}
			                     : Extra{(size - Flat) / OneFlatX, (size - Flat) % OneFlatX, 0};
		}
	};

	/** The first and the last corner of a single block's face, from the block's place. */
	struct FaceCorners {
		float first[3], last[3];

		FaceCorners(BlockSide side, float x, float y, float spread) {
			const int across = side <= BlockSide::East ? 0 : side <= BlockSide::South ? 1 : 2;
			const bool far = side == BlockSide::East || side == BlockSide::South ||
			                 side == BlockSide::Bottom;
			for (int i = 0; i < 3; i++) {
				first[i] = i == across ? (far ? 1.f : 0.f) : -spread;
				last[i] = i == across ? first[i] : 1.f + spread;
			}
			first[0] += x;
			first[1] += y;
			last[0] += x;
			last[1] += y;
		}
	};

	/** Faces of one chunk that look the same way. */
	struct BlockBatch {
		/** Aligned to 16 bytes, and has to stay as it is until the next frame is complete. */
		const BlockFace *faces;
		int count;
		BlockSide side;
		/**
		 * Some of it may be so close to the eye, or so far beside the picture, that the
		 * GS cannot draw it. `Gfx` leaves such faces out. See `NeedsClipping`.
		 */
		bool near;
		/** Where the chunk is, from the eye. */
		float x, y;
		/**
		 * How much larger the faces are drawn on every side, in blocks. A corner of a small
		 * face can be in the middle of the edge of a large one, and the GS rounds them to
		 * different places. This covers the gap.
		 */
		float spread;
		/** The rows of the picture that it is in. */
		float top, bottom;
	};

	/** The map as seen from somewhere. */
	struct BlockScene {
		Camera cam;
		const Atmosphere *atmosphere;
		enum { NumWaves = 64 };
		uint8_t waves[NumWaves];
		/** The nearest first. */
		const BlockBatch *batches;
		int count;
		/** The faces that `Gfx` leaves out, cut to size. Their alpha is for `Spotlight`. */
		const SolidVertex *nearFaces;
		int nearCount;
	};

	/**
	 * True if VU1 leaves a face with this corner to the CPU: a corner in camera space,
	 * times the scale of the picture. The GS can only address 4096 pixels.
	 */
	constexpr float GuardBand = 1680.f;
	inline bool NeedsClipping(float x, float y, float ahead, float margin = 1.f) {
		const float limit = ahead * GuardBand / margin;
		return ahead < 0.5f * margin || x > limit || x < -limit || y > limit || y < -limit;
	}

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
		 * Starts the picture: the map, and `models` in it, which are triangles like for
		 * `Triangles`. Whatever is not covered gets the colour of the fog.
		 */
		virtual void Scene(const BlockScene &scene, const SolidVertex *models, int count) = 0;

		/**
		 * Makes a round part of the world brighter: by the alpha of its pixels, and
		 * less towards the edge. Has to come right after `Scene`. The light reaches
		 * `radiusX` and `radiusY` far, but most of it is in the middle third.
		 */
		virtual void Spotlight(float x, float y, float radiusX, float radiusY,
		                       float strength) = 0;

		/**
		 * Triangles, three vertices each, in front of everything so far. The depth
		 * decides between those of one call.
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
		/**
		 * Triangles from a picture of `PictureWidth` texels per line, blended by its
		 * alpha (0x80 covers what is behind). It must stay as it
		 * is until the next frame is complete. It is best to have triangles with the
		 * same lines together, and no triangle may use more than 128 lines.
		 */
		virtual void Picture(const uint32_t *pixels, int lines, const PictureVertex *vertices,
		                     int count) = 0;
		/** The minimap window, `MinimapSize` pixels square. */
		virtual void Minimap(const uint16_t *pixels, bool changed, float x, float y) = 0;

	protected:
		/** Where in a pixel to take samples, for 1 to 4 of them. */
		enum { MaxSamples = 4 };
		static constexpr float SampleOffsets[MaxSamples][MaxSamples][2] = {
		  {{0.f, 0.f}},
		  {{-.25f, -.25f}, {.25f, .25f}},
		  {{-.3125f, .0625f}, {.0625f, -.3125f}, {.25f, .25f}},
		  {{-.125f, -.375f}, {.375f, -.125f}, {-.375f, .125f}, {.125f, .375f}}};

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

	constexpr int MinimapSize = 128, PictureWidth = 256;
} // namespace ps2
