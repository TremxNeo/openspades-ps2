// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "camera.h"

namespace ps2 {
	/** A mesh corner in camera space, with a texture position. */
	struct Corner {
		float right, down, ahead;
		float u, v;
	};

	enum { MaxClipped = 12 };

	/** Cuts away the part of a polygon where `distance` is negative. */
	template <class DistanceFn>
	inline int ClipAgainst(const Corner *in, int count, Corner *out, DistanceFn distance) {
		int n = 0;
		for (int i = 0; i < count; i++) {
			const Corner &a = in[i], &b = in[i + 1 < count ? i + 1 : 0];
			const float da = distance(a), db = distance(b);
			if (da >= 0.f)
				out[n++] = a;
			if ((da >= 0.f) != (db >= 0.f)) {
				const float t = da / (da - db);
				Corner &c = out[n++];
				c.right = a.right + (b.right - a.right) * t;
				c.down = a.down + (b.down - a.down) * t;
				c.ahead = a.ahead + (b.ahead - a.ahead) * t;
				c.u = a.u + (b.u - a.u) * t;
				c.v = a.v + (b.v - a.v) * t;
			}
		}
		return n;
	}

	/**
	 * Clips polygons to a view one and a half times as wide as the picture. The GS
	 * cuts the rest off itself, but it can only address 4096 pixels.
	 */
	class ViewClipper {
		float limitX, limitY, near;

	public:
		ViewClipper(const Camera &cam, float near)
		    : limitX(cam.tanX * 1.5f), limitY(cam.tanY * 1.5f), near(near) {}

		enum class Side { Inside, Outside, Across };

		/** Where the points are. `Outside` means that nothing between them is in view. */
		Side Check(const Corner *points, int count) const {
			int outside = 0, behind = 0, right = 0, left = 0, below = 0, above = 0;
			for (int i = 0; i < count; i++) {
				const Corner &c = points[i];
				const float x = c.ahead * limitX, y = c.ahead * limitY;
				const bool b = c.ahead < near, r = c.right > x, l = c.right < -x, d = c.down > y,
				           u = c.down < -y;
				behind += b;
				right += r;
				left += l;
				below += d;
				above += u;
				outside |= b | r | l | d | u;
			}
			if (!outside)
				return Side::Inside;
			if (behind == count || right == count || left == count || below == count ||
			    above == count)
				return Side::Outside;
			return Side::Across;
		}

		/**
		 * `polygon` has `count` corners and room for `MaxClipped`. Returns how many
		 * are left; fewer than 3 means nothing is in view.
		 */
		int Clip(Corner *polygon, int count) const {
			// most polygons are either wholly inside or wholly outside
			const Side side = Check(polygon, count);
			if (side != Side::Across)
				return side == Side::Inside ? count : 0;

			Corner other[MaxClipped];
			const float x = limitX, y = limitY, n = near;
			count = ClipAgainst(polygon, count, other, [=](const Corner &c) { return c.ahead - n; });
			count = ClipAgainst(other, count, polygon,
			                    [=](const Corner &c) { return c.ahead * x - c.right; });
			count = ClipAgainst(polygon, count, other,
			                    [=](const Corner &c) { return c.ahead * x + c.right; });
			count = ClipAgainst(other, count, polygon,
			                    [=](const Corner &c) { return c.ahead * y - c.down; });
			count = ClipAgainst(polygon, count, other,
			                    [=](const Corner &c) { return c.ahead * y + c.down; });
			for (int i = 0; i < count; i++)
				polygon[i] = other[i];
			return count;
		}
	};
} // namespace ps2
