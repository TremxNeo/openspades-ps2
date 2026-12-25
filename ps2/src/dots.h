// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include "atmosphere.h"
#include "camera.h"

namespace ps2 {
	/**
	 * A small thing that flies around, and is drawn as a flat square. There can be many of
	 * them, so this is one line of the CPU's cache, and VU0 does the work for four numbers
	 * at once.
	 */
	struct alignas(64) Dot {
		float x, y, z, radius;
		float velocityX, velocityY, velocityZ;
		/** In seconds. It fades away in the last one. */
		float timeLeft;
		/** The colour as it is lit, each 0 to 255. */
		float r, g, b;
		/** How much of the speed it loses in a second. */
		float drag;
		/** How much of the player's gravity it feels. */
		float gravity;
		/** Without the light. */
		uint32_t color;
		/** Not 0 if it gives light, and does not need any. */
		float glow;
		float unused;
	};

	/** What `MoveDot` needs to know about the time that has passed. */
	struct alignas(16) DotStep {
		/** Seconds, 1, 64, and what gravity adds to the speed. */
		float dt, one, offset, fall;

		explicit DotStep(float dt) : dt(dt), one(1.f), offset(64.f), fall(32.f * dt) {}
	};
	/**
	 * Lets it fly on if it stays in the block where it is, and returns true. Otherwise it
	 * is up to the caller to look what is there.
	 */
	bool MoveDot(Dot &dot, const DotStep &step);

	/** How to draw dots. Everything is in the order in which VU0 loads it. */
	struct alignas(16) DotView {
		/** What each coordinate adds to the place in the picture, times the distance. */
		float axes[3][4], origin[4];
		/** From there to sixteenths of a pixel, then to the depth, and the most of that. */
		float scale[4];
		/** The middle of the picture. */
		float middle[4];
		/** Half the size of something in the distance of 1 block. */
		float size[4];
		float eye[4];
		/** The fog's colour. */
		float fog[4];
		/** Steps in the fog's table per block, how many there are, and the smallest size. */
		float steps, mostSteps, smallest, opaque;
		const Atmosphere::Seen *seen;

		/**
		 * For a picture of `width` times `height`, whose top left corner has the
		 * coordinate `corner`.
		 */
		DotView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
		        float corner, float depth, float mostDepth);

		/**
		 * Writes a sprite for the GS for each dot that is in the picture: its RGBAQ, something to
		 * ignore, and two XYZ2. `out` starts at a multiple of 16. Returns how many there are.
		 */
		int Draw(const Dot *dots, int count, uint64_t *out) const;
	};
} // namespace ps2
