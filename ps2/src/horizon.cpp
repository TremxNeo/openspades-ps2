// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "horizon.h"

#include <algorithm>
#include <cmath>

namespace ps2 {
	namespace {
		/** A slope that hides all of the map. */
		constexpr float Everything = 1.e+6f;
	} // namespace

	void Horizon::Follow(const SurfaceMap &surface, const Camera &cam) {
		cosYaw = cam.cosYaw;
		sinYaw = cam.sinYaw;
		eyeZ = cam.z;
		// How far ahead along the ground something at the upper or lower edge of the
		// picture is, for each block of its distance. A little more than the picture,
		// because samples are not taken at the same place.
		const float edge = cam.tanY * 1.02f;
		const float ahead = cam.cosPitch - edge * fabsf(cam.sinPitch);
		const int x = static_cast<int>(floorf(cam.x)), y = static_cast<int>(floorf(cam.y));
		const uint8_t *const ground = surface.Ground();
		// spectators can be inside of a hill, and look out of it
		const bool buried = cam.z > ground[SurfaceMap::GroundX(x) + SurfaceMap::GroundY(y)];
		valid = ahead > 0.35f && !buried;
		if (!valid)
			return;
		width = cam.tanX * 1.02f / ahead;
		highest = (edge * cam.cosPitch - cam.sinPitch) / (cam.cosPitch + edge * cam.sinPitch);
		for (int z = 0; z < 64; z++)
			heights[z] = cam.z - static_cast<float>(z);
		std::fill(hasRows, hasRows + 4, false);
		for (int i = 0; i < NumBeams; i++)
			FollowBeam(ground, cam, i);
	}

	void Horizon::MakeRows(int way, const Camera &cam) {
		const bool alongX = way < 2;
		const int direction = (way & 1) ? 1 : -1;
		const float eye = alongX ? cam.x : cam.y;
		int at = static_cast<int>(floorf(eye)) + direction;
		// Further away there is no need to look at every row.
		constexpr int Near = 32, Middle = 48;
		for (int i = 0; i < NumRows; i++) {
			Row &row = rows[way][i];
			row.distance = (static_cast<float>(at) + 0.5f - eye) * static_cast<float>(direction);
			row.perDistance = 1.f / row.distance;
			row.index = alongX ? SurfaceMap::GroundX(at) : SurfaceMap::GroundY(at);
			row.shift = i < Near ? 0 : i < Middle ? 1 : 2;
			at += direction * (1 << row.shift);
		}
		// for all that are left
		rows[way][NumRows - 1].distance = 1.e+5f;
		hasRows[way] = true;
	}

	void Horizon::FollowBeam(const uint8_t *ground, const Camera &cam, int beam) {
		// the two edges, as the way to go for each block ahead
		constexpr float Step = 2.f / NumBeams;
		const float left = width * (Step * static_cast<float>(beam) - 1.f),
		            right = left + width * Step;
		const float x0 = cosYaw - sinYaw * left, y0 = sinYaw + cosYaw * left;
		const float x1 = cosYaw - sinYaw * right, y1 = sinYaw + cosYaw * right;
		// It goes from one row of columns to the next, and looks at those that the beam
		// goes through in the middle of the row. All lines of sight in it have to go
		// through one of them.
		const bool alongX = fabsf(x0 + x1) > fabsf(y0 + y1);
		float way0 = alongX ? x0 : y0, way1 = alongX ? x1 : y1;
		const int way = (alongX ? 0 : 2) + (way0 > 0.f ? 1 : 0);
		if (!hasRows[way])
			MakeRows(way, cam);
		way0 = 1.f / fabsf(way0);
		way1 = 1.f / fabsf(way1);
		float move0 = (alongX ? y0 : x0) * way0, move1 = (alongX ? y1 : x1) * way1;
		if (move0 > move1)
			std::swap(move0, move1);
		// always positive, so that it can be rounded down in the quick way
		const float place = (alongX ? cam.y : cam.x) + 1024.f;
		const float closest = fminf(way0, way1), furthest = fmaxf(way0, way1);
		if (alongX)
			FollowRows<true>(ground, rows[way], place, move0, move1, closest, furthest, beam);
		else
			FollowRows<false>(ground, rows[way], place, move0, move1, closest, furthest, beam);
	}

	template <bool AlongX>
	inline void Horizon::FollowRows(const uint8_t *ground, const Row *row, float place, float move0,
	                                float move1, float closest, float furthest, int beam) {
		const auto across = [](int at) {
			return AlongX ? SurfaceMap::GroundY(at) : SurfaceMap::GroundX(at);
		};
		const float perClosest = 1.f / closest, perFurthest = 1.f / furthest;
		// Where it crosses the rows, in 1/65536 blocks: that is a lot quicker than a float
		// that has to be turned into a number for each row.
		int at0 = static_cast<int>((place + move0 * row->distance) * 65536.f),
		    at1 = static_cast<int>((place + move1 * row->distance) * 65536.f);
		const int step0 = static_cast<int>(move0 * 65536.f), step1 = static_cast<int>(move1 * 65536.f);
		const float limitStep = static_cast<float>(+RingSize) * perFurthest;
		float limit = 0.f;
		float best = -1.e+9f; // for each row instead of each block ahead
		for (int ring = 0; ring < NumRings; ring++, limit += limitStep) {
			// only what is closer than the ring for every line of sight
			for (; row->distance <= limit; row++) {
				int at = at0 >> 16;
				const int last = at1 >> 16;
				at0 += step0 << row->shift;
				at1 += step1 << row->shift;
				const uint8_t *const line = ground + row->index;
				int z = std::max(line[across(at)], line[across(last)]);
				while (++at < last)
					z = std::max<int>(z, line[across(at)]);
				best = fmaxf(best, heights[z] * row->perDistance);
			}
			// the end of the beam that is worse, for every line of sight in it
			const float known = best * (best > 0.f ? perFurthest : perClosest);
			if (known > highest) {
				// nothing behind that is in the picture
				for (; ring < NumRings; ring++)
					slopes[ring][beam] = Everything;
				return;
			}
			slopes[ring][beam] = known;
		}
	}

	float Horizon::GetHidden(float x, float y, float size) const {
		if (!valid)
			return 64.f;
		// its corners, as blocks ahead and to the right of the eye
		const float aheadX = size * cosYaw, aheadY = size * sinYaw;
		const float sideX = -aheadY, sideY = aheadX;
		const float ahead = x * cosYaw + y * sinYaw, side = y * cosYaw - x * sinYaw;
		const float closest = ahead + std::min(aheadX, 0.f) + std::min(aheadY, 0.f),
		            furthest = ahead + std::max(aheadX, 0.f) + std::max(aheadY, 0.f);
		if (closest < static_cast<float>(+RingSize))
			return 64.f;
		float left = side / ahead, right = left;
		const auto include = [&](float s, float a) {
			const float t = s / a;
			left = std::min(left, t);
			right = std::max(right, t);
		};
		include(side + sideX, ahead + aheadX);
		include(side + sideY, ahead + aheadY);
		include(side + sideX + sideY, ahead + aheadX + aheadY);

		const float scale = NumBeams * 0.5f / width;
		// a little more on both sides for what is rounded
		const int first = std::max(static_cast<int>((left + width) * scale - 0.01f), 0),
		          last = std::min(static_cast<int>((right + width) * scale + 0.01f), NumBeams - 1);
		const float *const ring =
		  slopes[std::min(static_cast<int>(closest * (1.f / RingSize)), NumRings - 1)];
		float slope = 1.e+9f;
		for (int i = first; i <= last; i++)
			slope = std::min(slope, ring[i]);
		if (first > last)
			return 64.f;
		return eyeZ - slope * (slope > 0.f ? closest : furthest);
	}
} // namespace ps2
