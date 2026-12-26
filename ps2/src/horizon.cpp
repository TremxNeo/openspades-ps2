// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "horizon.h"

#include <algorithm>
#include <cmath>

#include "vu0.h"

namespace ps2 {
	namespace {
		/** Slopes of something that hides all of the map, and of nothing. */
		constexpr float Everything = 1.e+6f, Nothing = -1.e+9f;

		/** Where a column is in its row, see `SurfaceMap::Ground`. */
		struct Places {
			/** The map repeats, and beams can go over its edges. */
			enum { Before = 1024, Count = 3 * 1024 };
			uint32_t x[Count], y[Count];

			Places() {
				for (int i = 0; i < Count; i++) {
					x[i] = SurfaceMap::GroundX(i);
					y[i] = SurfaceMap::GroundY(i);
				}
			}
		};
		const Places places;

		// All of these work on four numbers at a time, and up to 3 more than `count`.

		void AddTo(int *numbers, const int *more, int count) {
#if PS2_VU0
			const int *const end = numbers + count;
			do {
				asm volatile("lq       $8, 0(%0)\n"
				             "lq       $9, 0(%1)\n"
				             "addiu    %1, %1, 16\n"
				             "paddw    $8, $8, $9\n"
				             "sq       $8, 0(%0)\n"
				             "addiu    %0, %0, 16\n"
				             : "+r"(numbers), "+r"(more)
				             :
				             : "$8", "$9", "memory");
			} while (numbers < end);
#else
			for (int i = 0; i < count; i++)
				numbers[i] += more[i];
#endif
		}

		/**
		 * The lowest column that each beam goes through, into `lowest`: from the column at one
		 * of the lines to the one at the next, as `at` has them.
		 */
		inline void FindLowest(const uint8_t *line, const uint32_t *across, const int *at,
		                       int *lowest, const int *end) {
			const uint32_t *column = across + (*at >> 16);
			int z = line[*column];
#ifdef _EE
			// This is where most of the time goes. A loop has to have seven instructions, or the
			// CPU can leave it too early.
			asm volatile(".set push\n"
			             ".set noreorder\n"
			             "1: lh    $8, 6(%[at])\n"
			             "addiu    %[at], %[at], 4\n"
			             "sll      $8, $8, 2\n"
			             "addu     $8, $8, %[across]\n"
			             "beq      $8, %[column], 3f\n"
			             "move     $9, %[z]\n"
			             "2: lw    $10, 4(%[column])\n"
			             "addiu    %[column], %[column], 4\n"
			             "addu     $10, $10, %[line]\n"
			             "lbu      %[z], 0($10)\n"
			             "nop\n"
			             "bne      %[column], $8, 2b\n"
			             "pmaxw    $9, $9, %[z]\n"
			             "3: addiu %[lowest], %[lowest], 4\n"
			             "bne      %[lowest], %[end], 1b\n"
			             "sw       $9, -4(%[lowest])\n"
			             ".set pop\n"
			             : [at] "+r"(at), [column] "+r"(column), [z] "+r"(z), [lowest] "+r"(lowest)
			             : [across] "r"(across), [line] "r"(line), [end] "r"(end)
			             : "$8", "$9", "$10", "memory");
#else
			do {
				const uint32_t *const to = across + (*++at >> 16);
				int low = z;
				while (column != to) {
					z = line[*++column];
					low = std::max(low, z);
				}
				*lowest++ = low;
			} while (lowest != end);
#endif
		}

		/** `slopes` are at least those of something at this distance, and at each z. */
		void Raise(float *slopes, const int *z, int count, float eyeZ, float perDistance) {
#if PS2_VU0
			const float *const end = slopes + count;
			asm volatile("mfc1     $8, %0\n"
			             "mfc1     $9, %1\n"
			             "pcpyld   $8, $9, $8\n"
			             "qmtc2    $8, $vf1\n"
			             :
			             : "f"(eyeZ), "f"(-perDistance)
			             : "$8", "$9");
			do {
				asm volatile("lqc2     $vf2, 0(%1)\n"
				             "lqc2     $vf3, 0(%0)\n"
				             "vitof0.xyzw $vf2, $vf2\n"
				             "addiu    %1, %1, 16\n"
				             "vsubx.xyzw $vf2, $vf2, $vf1x\n"
				             "vmulz.xyzw $vf2, $vf2, $vf1z\n"
				             "vmax.xyzw $vf3, $vf3, $vf2\n"
				             "sqc2     $vf3, 0(%0)\n"
				             "addiu    %0, %0, 16\n"
				             : "+r"(slopes), "+r"(z)
				             :
				             : "memory");
			} while (slopes < end);
#else
			for (int i = 0; i < count; i++)
				slopes[i] = std::max(slopes[i], (static_cast<float>(z[i]) - eyeZ) * -perDistance);
#endif
		}

		/**
		 * From slopes for each block of the way to `out`, for each block ahead: `least` and
		 * `most` blocks of the way are that, for the two sides of a beam. Those that are more
		 * than `highest` become `Everything`, and their `isHigh` is not 0.
		 */
		void Finish(float *slopes, const float *least, const float *most, float highest, float *out,
		            int *isHigh, int count) {
#if PS2_VU0
			asm volatile("mfc1     $8, %0\n"
			             "mfc1     $9, %1\n"
			             "pcpyld   $8, $9, $8\n"
			             "qmtc2    $8, $vf1\n"
			             :
			             : "f"(highest), "f"(Everything)
			             : "$8", "$9");
			for (int i = 0; i < count; i += 4)
				asm volatile("lqc2     $vf2, 0(%0)\n"
				             "lqc2     $vf3, 0(%1)\n"
				             "lqc2     $vf4, 0(%2)\n"
				             "vmaxx.xyzw  $vf5, $vf2, $vf0x\n"
				             "vminix.xyzw $vf6, $vf2, $vf0x\n"
				             "vmula.xyzw  $ACC, $vf5, $vf3\n"
				             "vmadd.xyzw  $vf5, $vf6, $vf4\n"
				             "vaddz.xyzw  $vf7, $vf0, $vf1z\n"
				             "vsubx.xyzw  $vf6, $vf5, $vf1x\n"
				             "qmfc2    $8, $vf5\n"
				             "qmfc2    $10, $vf7\n"
				             "qmfc2    $9, $vf6\n"
				             "pcgtw    $9, $9, $0\n"
				             "qmfc2    $11, $vf2\n"
				             "sq       $9, 0(%4)\n"
				             "pand     $10, $10, $9\n"
				             "pnor     $9, $9, $0\n"
				             "pand     $8, $8, $9\n"
				             "pand     $11, $11, $9\n"
				             "por      $8, $8, $10\n"
				             "por      $11, $11, $10\n"
				             "sq       $8, 0(%3)\n"
				             "sq       $11, 0(%0)\n"
				             :
				             : "r"(slopes + i), "r"(least + i), "r"(most + i), "r"(out + i),
				               "r"(isHigh + i)
				             : "$8", "$9", "$10", "$11", "memory");
#else
			for (int i = 0; i < count; i++) {
				out[i] = std::max(slopes[i], 0.f) * least[i] + std::min(slopes[i], 0.f) * most[i];
				isHigh[i] = out[i] > highest;
				if (isHigh[i])
					slopes[i] = out[i] = Everything;
			}
#endif
		}
	} // namespace

	void Horizon::Follow(const SurfaceMap &surface, const Camera &cam, float distance) {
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
		// and nobody should be that far away from the map
		const bool isLost = fabsf(cam.x) > Places::Before / 2 || fabsf(cam.y) > Places::Before / 2;
		valid = ahead > 0.35f && !buried && !isLost;
		if (!valid)
			return;
		width = cam.tanX * 1.02f / ahead;
		numRings = std::min(static_cast<int>(ceilf(distance * (1.f / RingSize))) + 1,
		                    static_cast<int>(NumRings));
		// lines of sight that go up more than this are over the picture
		const float highest =
		  (edge * cam.cosPitch - cam.sinPitch) / (cam.cosPitch + edge * cam.sinPitch);

		for (int i = 0; i < NumBeams; i++) {
			const float side = width * (2.f / NumBeams) * (static_cast<float>(i) + 0.5f) - width;
			const float wayX = cosYaw - sinYaw * side, wayY = sinYaw + cosYaw * side;
			beams[i].way = static_cast<uint8_t>(fabsf(wayX) > fabsf(wayY)
			                                      ? (wayX > 0.f ? TowardsHighX : TowardsLowX)
			                                      : (wayY > 0.f ? TowardsHighY : TowardsLowY));
		}
		std::fill(lastRing, lastRing + NumWays, 0);
		int lane = 0;
		for (int first = 0, end; first < NumBeams; first = end) {
			for (end = first + 1; end < NumBeams && beams[end].way == beams[first].way;)
				end++;
			beams[first].lane = static_cast<uint8_t>(lane);
			if (beams[first].way <= TowardsHighX)
				FollowBeams<true>(ground, cam, highest, first, end);
			else
				FollowBeams<false>(ground, cam, highest, first, end);
			lane += (end - first + 3) & ~3;
		}
	}

	template <bool AlongX>
	void Horizon::FollowBeams(const uint8_t *ground, const Camera &cam, float highest, int first,
	                          int end) {
		const uint32_t *const along = AlongX ? places.x : places.y,
		                *const across = AlongX ? places.y : places.x;

		// All of them look at one row of columns after the other, and at those that they go
		// through in the middle of the row. All lines of sight have to go through one of them.
		// Beams next to each other share the column at the line between them, so they are
		// sorted by where they are across the way.
		const int way = beams[first].way, firstLane = beams[first].lane, count = end - first;
		const bool towardsHigh = way == TowardsHighX || way == TowardsHighY;
		const bool backwards = AlongX != towardsHigh;
		const int direction = towardsHigh ? 1 : -1;

		const float eye = AlongX ? cam.x : cam.y;
		int row = static_cast<int>(floorf(eye)) + direction;
		float distance = (static_cast<float>(row) + 0.5f - eye) * static_cast<float>(direction);
		row += Places::Before;
		// always positive, so that it can be rounded down in the quick way
		const float place = (AlongX ? cam.y : cam.x) + static_cast<float>(+Places::Before);
		// For the lines between the beams: how many blocks of the way there are for each block
		// ahead, where they cross the next row, and how much further that is each time, in
		// 1/65536 blocks. That is a lot quicker than a float that has to be turned into a number.
		float forward[NumBeams + 1];
		alignas(16) int at[NumBeams + 4], step[NumBeams + 4];
		for (int i = 0; i <= count; i++) {
			const int line = backwards ? end - i : first + i;
			const float side = width * (2.f / NumBeams) * static_cast<float>(line) - width;
			const float wayX = cosYaw - sinYaw * side, wayY = sinYaw + cosYaw * side;
			forward[i] = fabsf(AlongX ? wayX : wayY);
			const float move = (AlongX ? wayY : wayX) / forward[i];
			at[i] = static_cast<int>((place + move * distance) * 65536.f);
			step[i] = static_cast<int>(move * 65536.f);
		}
		// the smaller and the larger one of both sides, and what a beam does not have to go to
		alignas(16) float least[NumBeams], most[NumBeams], best[NumBeams];
		alignas(16) int lowest[NumBeams], isHigh[NumBeams];
		uint8_t rings[NumBeams];
		for (int i = 0; i < count; i++) {
			beams[backwards ? end - 1 - i : first + i] = {static_cast<uint8_t>(way),
			                                              static_cast<uint8_t>(firstLane + i)};
			least[i] = fminf(forward[i], forward[i + 1]);
			most[i] = fmaxf(forward[i], forward[i + 1]);
			rings[i] = static_cast<uint8_t>(most[i] * static_cast<float>(numRings - 1)) + 1;
			best[i] = slopes[0][firstLane + i] = Nothing;
		}

		// those that still have to go on, in runs without a gap
		struct Run {
			uint8_t from, to;
		} runs[NumBeams] = {{0, static_cast<uint8_t>(count)}};
		int numRuns = 1;

		int size = 1; // further away there is no need to look at every row
		int rows = 0, ring = 0;
		while (numRuns && ++ring < numRings) {
			for (; distance <= static_cast<float>(ring * RingSize); rows++) {
				const uint8_t *const line = ground + along[row];
				for (const Run *run = runs, *const last = runs + numRuns; run != last; run++)
					FindLowest(line, across, at + run->from, lowest + run->from, lowest + run->to);
				Raise(best, lowest, count, eyeZ, 1.f / distance);
				row += direction * size;
				distance += static_cast<float>(size);
				AddTo(at, step, count + 1);
				if (rows == 31 || rows == 47) {
					// from now on twice as far each time
					size *= 2;
					AddTo(step, step, count + 1);
				}
			}

			Finish(best, least, most, highest, slopes[ring] + firstLane, isHigh, count);
			numRuns = 0;
			for (int i = 0, last = -1; i < count; i++) {
				// is nothing behind this in the picture, or near enough?
				if (isHigh[i] || ring >= rings[i]) {
					lowest[i] = 1 << 16; // so low that it does not change anything
					continue;
				}
				if (last != i)
					runs[numRuns++].from = static_cast<uint8_t>(i);
				last = i + 1;
				runs[numRuns - 1].to = static_cast<uint8_t>(last);
			}
		}
		lastRing[way] = std::min(ring, numRings - 1);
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
		if (first > last)
			return 64.f;
		// what is closer than all of it, for each way
		const float before[NumWays] = {-x - size, x, -y - size, y};
		const float *rings[NumWays];
		for (int i = 0; i < NumWays; i++)
			rings[i] = slopes[std::max(
			  0, std::min(static_cast<int>(before[i] * (1.f / RingSize)), lastRing[i]))];
		float slope = 1.e+9f;
		for (int i = first; i <= last; i++)
			slope = std::min(slope, rings[beams[i].way][beams[i].lane]);
		return eyeZ - slope * (slope > 0.f ? closest : furthest);
	}
} // namespace ps2
