// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include "atmosphere.h"
#include "camera.h"

namespace ps2 {
	class SurfaceMap;

	/**
	 * The waves: four of them that go different ways, so VU0 can do all of them at once. They
	 * only ever stand above the still water of the map, which is always there below them.
	 */
	struct alignas(16) WaterWaves {
		/** How high each one goes, and what a block along x or y changes in its angle. */
		float height[4], alongX[4], alongY[4];
		/** The angle at the corner of the map. */
		float start[4];
		/** How high the water stands without them. */
		float middle;

		/** Without `moving`, the water is flat. */
		explicit WaterWaves(float time, bool moving = true);
		/** How high the water stands above its level at some place. */
		float GetHeight(float x, float y) const;

		/** The least and the most of that. */
		static constexpr float Lowest = 0.04f, Middle = 0.21f, Highest = 0.38f;
	};

	/** The open water around the eye. */
	struct WaterArea {
		/** How many blocks along x and y, and how far from the eye the waves end. */
		enum { Size = 62, Reach = 30 };

		const SurfaceMap *surface;
		float time;
		/** The block with the lowest x and y. */
		int x, y;
		/** Which rows of blocks there are: from `first` to before `last`. */
		int first = 0, last = 0;
		/** For each row, a bit for each block with waves that is in the picture. */
		uint64_t blocks[Size];
		/** Those of them that are so close to the eye that the GS cannot draw them as they are. */
		uint64_t close[Size];
		/** For each row of corners, those that stay down, because still water is next to them. */
		uint64_t still[Size + 1];

		/** Leaves out what is not in the picture, or not in one of the `visible` chunks. */
		void Find(const Camera &cam, const SurfaceMap &surface, float time);
		/** Before `Find`: no chunk has water that one can see. */
		void Clear() { last = first = numParts = 0; }
		/** There is some in the 16x16 blocks that start at this place. */
		void AddPart(int x, int y) {
			if (numParts < MaxParts)
				parts[numParts++] = {x, y};
		}

	private:
		enum { MaxParts = 32 };
		struct Part {
			int x, y;
		} parts[MaxParts];
		int numParts = 0;
	};

	/** How to draw it. Everything is in the order in which VU0 loads it. */
	struct alignas(16) WaterView {
		/** What each coordinate adds to the place in the picture, times the distance. */
		float axes[3][4];
		/** What to add so that no wave is below 0. The depth in the distance 1. The most of a colour. */
		float middle, unused, depth, brightest;
		/** Each wave's height. */
		float height[4];
		/** For each wave, how steep it is along x and y, as the light sees it. */
		float slopes[4][4];
		/** The sine and the cosine of what a block along x and y does. */
		float turnX[2][4], turnY[2][4];
		float fog[4];
		/**
		 * How far the eye is above the lowest wave, how much brighter a slope towards
		 * the sun is, and how much of the light comes out of the water: the most, and how much
		 * of that goes away the flatter one looks at it.
		 */
		float above, slope, most, lost;
		/** Steps in the fog's table per block. The alpha for the eye, for each block, and the most. */
		float steps, alpha, fade, opaque;
		const Atmosphere::Seen *seen;
		const WaterArea &area;
		const Camera &cam;
		/** Sixteenths of a pixel: something in the distance 1, and the middle of the picture. */
		float scaleX, scaleY, middleX, middleY;

		/** As for a `DotView`, but with 16 bits for the depth. */
		WaterView(const WaterArea &area, const Camera &cam, const Atmosphere &atmosphere,
		          float width, float height, float corner, float depth);

		struct Vertex {
			uint64_t color, place;
		};
		/** What comes before each strip. The number of vertices is added to the third one. */
		struct alignas(16) Head {
			uint64_t words[6];
		};
		/**
		 * Writes triangle strips: a `Head`, and then RGBAQ and XYZ2 for each vertex. Stops
		 * when `limit` is near. Returns the end of it.
		 */
		uint64_t *Draw(const Head &head, uint64_t *out, const uint64_t *limit) const;

	private:
		/**
		 * `count` corners along x, the first of which is `x` and `y` from the eye. `sine` and
		 * `cosine` are those of the waves there. The colours are followed by 1, or by 0 for
		 * corners that stay down.
		 */
		void MakeCorners(float x, float y, const float (&sine)[4], const float (&cosine)[4],
		                 const uint32_t *colors, int count, Vertex *out) const;
		/**
		 * Cuts a block to what one can see of it. `corners` are those with the same x and
		 * then the next one, for the first y and for the second.
		 */
		uint64_t *DrawClose(const Head &head, uint64_t *out, const WaterWaves &waves, int column,
		                    int row, const Vertex *(&corners)[2]) const;
	};
} // namespace ps2
