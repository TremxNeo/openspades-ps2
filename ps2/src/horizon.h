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
		/** Has to come first. */
		void Follow(const SurfaceMap &surface, const Camera &cam);

		/**
		 * For a square of `size` blocks with its corner at (`x`, `y`) from the eye: the z
		 * from which on down nothing of it can be seen.
		 */
		float GetHidden(float x, float y, float size) const;

	private:
		enum { MaxDistance = 128, RingSize = 8, NumRings = MaxDistance / RingSize + 1, NumBeams = 64 };
		/** More than the number of rows that a beam looks at. */
		enum { NumRows = 88 };

		/** A row of columns across the way that a beam goes. */
		struct Row {
			float distance, perDistance;
			uint32_t index;
			/** The next one is 1 << `shift` blocks further. */
			int shift;
		};

		/** False if the picture has too much of the ground around the eye in it. */
		bool valid = false;
		float eyeZ, cosYaw, sinYaw;
		/** The beams are this far to each side, for each block ahead, together. */
		float width;
		/** Lines of sight that go up more than this for each block ahead are over the picture. */
		float highest;
		/**
		 * By the distance ahead: how far up a line of sight can go for each block ahead and
		 * still hit something closer than that.
		 */
		float slopes[NumRings][NumBeams];
		/** For the four ways that a beam can go, and how high each z is above the eye. */
		Row rows[4][NumRows];
		bool hasRows[4];
		float heights[64];

		void MakeRows(int way, const Camera &cam);
		void FollowBeam(const uint8_t *ground, const Camera &cam, int beam);
		/**
		 * `closest` and `furthest` are the blocks ahead for each row, at the two edges of the
		 * beam, and `move0` and `move1` the way across, from `place` on.
		 */
		template <bool AlongX>
		void FollowRows(const uint8_t *ground, const Row *row, float place, float move0, float move1,
		                float closest, float furthest, int beam);
	};
} // namespace ps2
