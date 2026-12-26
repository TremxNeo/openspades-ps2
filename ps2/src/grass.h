// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "atmosphere.h"
#include "camera.h"
#include "dots.h"

namespace ps2 {
	class SurfaceMap;

	/** Three corners: two on the ground, and the tip. */
	struct alignas(8) GrassBlade {
		/** From the corner of its patch, in 1/64 of a block. */
		uint8_t x, y;
		/** The block on which it stands. */
		uint8_t z;
		/** In 1/64 of a block. */
		uint8_t height;
		uint8_t r, g, b;
		/** Which of two winds it follows: 0 the first one, 255 the other. */
		uint8_t share;
	};
	static_assert(sizeof(GrassBlade) == 8, "it is loaded at once");

	/**
	 * Short grass on green ground close to the eye. It always ends below the height of the eye,
	 * so nobody can hide behind it. The blades are made for 4x4 blocks at a time.
	 */
	class Grass {
	public:
		/** How many blocks along x and y of a patch, and how far away the last blade is. */
		enum { Size = 4, Reach = 14 };
		enum { PerBlock = 6, MaxBlades = Size * Size * PerBlock };
		static constexpr float Highest = .42f;

		struct alignas(64) Patch {
			/** What it was made for: a line of the cache of `SurfaceMap`, and where that is. */
			uint32_t cells[Size * Size];
			int x, y;
			/** The ground is between them. */
			float top, bottom;
			/** Any number of them, from the first one on, is spread over all of the blocks. */
			int count;
			GrassBlade blades[MaxBlades];
		};
		/** A patch that one can see some of, and where it is when the map repeats itself. */
		struct Shown {
			const Patch *patch;
			float x, y;
			/** How many of the blades. */
			int count;
		};

		Grass();
		/** Starts a new frame without any. */
		void Clear() { shown.clear(); }
		/** Looks what can be seen of it in the 16x16 blocks that start at this place. */
		void AddPart(const Camera &cam, const SurfaceMap &surface, int x, int y, float plenty);
		const std::vector<Shown> &GetShown() const { return shown; }
		/** For the wind. */
		void SetTime(float t) {
			time = t;
			toMake = 4;
		}
		float GetTime() const { return time; }

	private:
		/** Enough for all that is within `Reach`. */
		enum { PerSide = 8 };
		std::unique_ptr<Patch[]> patches;
		std::vector<Shown> shown;
		float time = 0.f;
		int toMake = 0;

		static void Make(Patch &patch, const SurfaceMap &surface);
	};

	struct GrassView : DotView {
		/** Half the width of a blade in the distance 1. */
		alignas(16) float wide[4];
		const Atmosphere &atmosphere;

		GrassView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
		          float corner, float depth);

		/** 64-bit words for each of them. */
		enum { Words = 5 };
		/**
		 * Writes a triangle for each blade that is in the picture: RGBAQ, XYZ2 twice, RGBAQ, XYZ2.
		 * Returns how many there are, not more than `room`.
		 */
		int Draw(const Grass &grass, uint64_t *out, int room) const;

	private:
		/** What is the same for a patch. The unit is that of a `GrassBlade`. */
		struct alignas(16) Around {
			/** What x and y add to the place in the picture, and the corner of the patch. */
			float axes[2][4], origin[4];
			/**
			 * The corner from the eye. How far the grass reaches, squared, and what is lost of
			 * its height on the way there, for a height in blocks.
			 */
			float x, y, reach, fade;
			/** How far the wind bends the tips. Nothing is above `limit`. All of the height. */
			float wind, unused, limit, whole;
			/** How much further the other wind bends them. */
			float more, unused2[3];
			/** The fog's part of the colour, and the blade's at the ground and at the tip. */
			float fog[4], below[4], above[4];
		};
		uint64_t *DrawPatch(const GrassBlade *blades, int count, const Around &around,
		                    uint64_t *out) const;
	};
} // namespace ps2
