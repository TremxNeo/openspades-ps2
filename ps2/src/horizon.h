// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "camera.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * What the ground hides: hills, walls, and everything else that goes down to the
	 * bottom of the map without a gap. A fan of beams follows the ground away from the eye.
	 * For each of them this keeps the steepest slope that is blocked, up to some
	 * distances.
	 *
	 * It never says that something is hidden if any of it can be seen, except through
	 * the hair-thin gaps between large faces.
	 */
	class Horizon {
	public:
		/** Has to come first. What is further away than `distance` does not matter. */
		void Follow(const SurfaceMap &surface, const Camera &cam, float distance);

		/**
		 * For a square of `size` blocks with its corner at (`x`, `y`) from the eye: the z
		 * from which on down nothing of it can be seen.
		 */
		float GetHidden(float x, float y, float size) const;

	private:
		enum { MaxDistance = 192, RingSize = 8, NumRings = MaxDistance / RingSize + 1, NumBeams = 64 };
		/** The four ways that a beam can go: from one row of columns across it to the next. */
		enum { TowardsLowX, TowardsHighX, TowardsLowY, TowardsHighY, NumWays };

		/** False if the picture has too much of the ground around the eye in it. */
		bool valid = false;
		float eyeZ, cosYaw, sinYaw;
		/** The beams are this far to each side, for each block ahead, together. */
		float width;
		/** How many rings there are. */
		int numRings;
		struct Beam {
			uint8_t way, lane;
		};
		Beam beams[NumBeams];
		/** The beams of each way start with a multiple of 4, for VU0. */
		enum { NumLanes = NumBeams + 3 * NumWays };
		/**
		 * How far up a line of sight can go for each block ahead, and still hit something in
		 * one of the first `RingSize` * i blocks of the way that the beam goes.
		 */
		alignas(16) float slopes[NumRings][NumLanes];
		/** Further rings would be like this one. */
		int lastRing[NumWays];

		/** Beams that go the same way, from `first` to `end`. */
		template <bool AlongX>
		void FollowBeams(const uint8_t *ground, const Camera &cam, float highest, int first, int end);
	};
} // namespace ps2
