// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What the game needs from the graphics hardware. `gfx_ps2.cpp` does it with the
// GS; `host/gfx_host.cpp` does the same in software so that pictures can be
// checked on a PC. Coordinates are pixels of the 640x448 picture.
#pragma once

#include <cmath>
#include <cstdint>

#include "atmosphere.h"
#include "camera.h"
#include "dots.h"

namespace ps2 {
	struct Brick;
	struct WaterArea;
	class Grass;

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
		/** Water: a `WaterSize`, which of `BlockScene::waves` it moves with. Others: a `FaceSize`. */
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

	/** The numbers of water: first those of single blocks, and then the same waves for 2x2. */
	struct WaterSize {
		enum { Double = 32 };
		static constexpr FaceSize::Extra More(int size) {
			return size < Double ? FaceSize::Extra{0, 0, 0} : FaceSize::Extra{1, 1, 0};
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
		/**
		 * Aligned to 16 bytes, and has to stay as it is until the next frame is complete.
		 * DMA takes two faces at a time, so if the number is odd, one with only zeros has to
		 * follow. VIF1 would read anything else as commands.
		 */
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
		/** Where waves go on top of it, or null. */
		const WaterArea *water;
		/** What grows on it, or null. */
		const Grass *grass;
	};

	/** A rectangle of a voxel model, just as VU1 takes it. */
	struct ModelFace {
		/**
		 * Opposite corners, in voxels. They are equal along the first or the last axis.
		 * So for those that look along the model's y, x and y change places.
		 */
		uint8_t first[3];
		/** 1 for the model's custom colour, on top of this one. */
		uint8_t custom;
		uint8_t last[3], zero1;
		uint8_t r, g, b, zero2;
	};
	static_assert(sizeof(ModelFace) == 12, "VU1 needs it like that");

	/** Where a model is. VU0 reads and writes this and `ModelBatch` in fours of numbers. */
	struct alignas(16) ModelPlace {
		struct alignas(16) Axis : spades::Vector3 {
			float unused;
			Axis &operator=(const spades::Vector3 &v) {
				static_cast<spades::Vector3 &>(*this) = v;
				unused = 0.f;
				return *this;
			}
		};
		/** In camera space, for one voxel. */
		Axis axes[3];
		spades::Vector3 origin;
		/** The depth of something is this divided by its distance. */
		float depth;
	};
	static_assert(sizeof(ModelPlace) == 64, "VU0 needs it like that");

	/** Faces of a model that look the same way. The GS can draw all of them as they are. */
	struct alignas(16) ModelBatch {
		/** What to multiply colours with, the custom colour, and what to add to both. */
		float light[3], unused, custom[3], unused2, fog[3];
		/**
		 * Less than 0x80 mixes it with what is behind. At night, this is `NightAlpha` and how much
		 * light it gets from the flashlight, as the alpha of a block has it.
		 */
		float alpha;
		/** The GS only looks at what is below that. */
		static constexpr float NightAlpha = 256.f;
		/**
		 * Aligned to 16 bytes, and has to stay as it is until the next frame is complete,
		 * except if `brief`.
		 */
		const ModelFace *faces;
		/** DMA takes four at a time. */
		int count;
		/** The rectangles are drawn this much larger on every side, in voxels. */
		float spread;
		/** The number of its `ModelPlace`. */
		uint16_t place;
		/** Which axis they look along. */
		uint8_t axis;
		bool brief;
	};

	/**
	 * Things that are not part of the map: models, triangles with three vertices each, and
	 * dots and bricks, but those only in `Scene`.
	 */
	struct Solids {
		const ModelPlace *places;
		const ModelBatch *batches;
		int batchCount;
		const SolidVertex *vertices;
		int vertexCount;
		const Dot *dots;
		int dotCount;
		const Brick *bricks;
		int brickCount;
	};

	/**
	 * How far beside the middle of the picture something may reach, in pixels. The GS can
	 * only address 4096, and a corner beyond that shows up on the opposite side.
	 */
	constexpr float GuardBand = 1680.f;
	/** The GS gets up to this many lines for each of the `ViewH` of the layout, in 720p. */
	constexpr float MostLines = 720.f / ViewH;
	/**
	 * True if VU1 leaves a face with this corner to the CPU: a corner in camera space,
	 * times the scale of the picture.
	 */
	inline bool NeedsClipping(float x, float y, float ahead, float margin = 1.f) {
		const float limit = ahead * GuardBand / margin;
		return ahead < 0.5f * margin || x > limit || x < -limit || y > limit || y < -limit;
	}

	class Gfx {
	public:
		/** The most samples per pixel that `Scene` can take. */
		enum { MaxSamples = 8 };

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
		 * Starts the picture: the map, and what is in it. Whatever is not covered gets the
		 * colour of the fog.
		 */
		virtual void Scene(const BlockScene &scene, const Solids &solids) = 0;

		/** A round light. It reaches `radiusX` and `radiusY` far, but most is in the middle third. */
		struct Spot {
			float x, y, radiusX, radiusY, strength;
			spades::Vector3 color;
		};
		/**
		 * Makes a round part of the world brighter: by the alpha of its pixels, and
		 * less towards the edge. Has to come right after `Scene`.
		 */
		virtual void Spotlight(const Spot &spot) = 0;
		/** Its usual colour, as in ClientPlayer::AddToSceneFirstPersonView. */
		static spades::Vector3 SpotlightColor() { return spades::MakeVector3(1.f, .6f, .4f); }

		/**
		 * Makes the parts of the map behind triangles brighter: their own colour times `color`
		 * (0x80 = 1) is added. Where triangles overlap, one after the other does that. Has to
		 * come after `Scene`. What is closer than the triangles stays as it is, if
		 * `CanHideLight`, and so does the sky.
		 */
		virtual void Shine(const SolidVertex *vertices, int count) = 0;
		virtual bool CanHideLight() const = 0;

		/**
		 * For the night, right after `Scene`, instead of `Spotlight` and `Shine`: everything
		 * becomes black, but for what is in the light of `spot`, if there is one, and of the
		 * triangles. In all the light of the day, that would look as it does now. The two are as
		 * strong as for `Spotlight` and `Shine`. `bright` needs no light, and is added on top,
		 * where nothing is in front of it. It has no bricks.
		 */
		virtual void Darken(const BlockScene &scene, const Spot *spot, const SolidVertex *vertices,
		                    int count, const Solids &bright) = 0;
		/**
		 * How bright that makes something for each colour, in a light like `SolidVertex` has it.
		 * The colours of the game are close to the square root of the light. By day, that makes
		 * little difference on top of the sun's.
		 */
		static uint32_t LightAtNight(uint32_t light) {
			uint32_t shown = 0x80000000U;
			for (int i = 0; i < 24; i += 8)
				shown |= static_cast<uint32_t>(sqrtf(static_cast<float>((light >> i & 255U) * 128U))) << i;
			return shown;
		}

		/**
		 * In front of everything so far, for the camera of `Scene`. The depth decides
		 * between those of one call.
		 */
		virtual void Held(const Solids &solids) = 0;

		/**
		 * Draws lines around the shape that all of this has together, in its colours, whatever
		 * is in front of it. For models of the camera of `Scene`, and after `Shine`, which needs
		 * what this uses.
		 */
		virtual void Outline(const Solids &solids) = 0;
		/** Where the shape goes for the lines, in pixels. */
		static constexpr int NumOutlineSteps = 8;
		static constexpr float OutlineSteps[NumOutlineSteps][2] = {
		  {1.5f, 0.f}, {-1.5f, 0.f}, {0.f, 1.5f}, {0.f, -1.5f},
		  {1.f, 1.f},  {-1.f, 1.f},  {1.f, -1.f}, {-1.f, -1.f}};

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
		/**
		 * The minimap window, `MinimapSize` pixels square, shows `size` pixels of a picture
		 * with the same size. That repeats itself, and starts at (`left`, `top`) of it. It must
		 * stay until the next frame is complete.
		 */
		virtual void Minimap(const uint16_t *pixels, bool changed, float left, float top,
		                     float size, float x, float y) = 0;

	protected:
		/**
		 * Where in a pixel to take samples, for 1 to 8 of them, in sixteenths of a pixel. No
		 * two of them share a row or a column, so that steep and flat edges get as many shades
		 * as there are samples.
		 */
		static constexpr int8_t SampleOffsets[MaxSamples][MaxSamples][2] = {
		  {{0, 0}},
		  {{-4, -4}, {4, 4}},
		  {{-5, 1}, {1, -5}, {4, 4}},
		  {{-2, -6}, {6, -2}, {-6, 2}, {2, 6}},
		  {{-3, 0}, {3, -3}, {0, 6}, {6, 3}, {-6, -6}},
		  {{-1, -1}, {-4, 4}, {4, -4}, {1, 7}, {7, 1}, {-7, -7}},
		  {{0, 0}, {-5, 2}, {2, -5}, {5, 5}, {-2, 7}, {7, -2}, {-7, -7}},
		  {{1, 1}, {-5, -1}, {-1, -5}, {-3, 5}, {5, -3}, {3, 7}, {7, 3}, {-7, -7}}};

		/** Brightness of `Gfx/Spotlight.jpg`, from the centre to the edge. */
		struct SpotlightRing {
			float radius, brightness;
		};
		enum { NumSpotlightRings = 7 };
		static constexpr SpotlightRing SpotlightRings[NumSpotlightRings] = {
		  {0.f, 1.f},   {.24f, .97f}, {.29f, .8f}, {.34f, .3f},
		  {.42f, .2f}, {.62f, .08f}, {.92f, 0.f}};

		float squeeze = 1.f, squeezeOffset = 0.f;
		float Squeezed(float x) const { return x * squeeze + squeezeOffset; }
	};

	/** For `Gfx::SetSqueeze`, on 16:9 screens. */
	constexpr float WideSqueeze = 0.75f;

	constexpr int MinimapSize = 128, PictureWidth = 256;
} // namespace ps2
