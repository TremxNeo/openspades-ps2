// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "water.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "bits.h"
#include "clip.h"
#include "gfx.h"
#include "surface_map.h"
#include "vu0.h"

namespace ps2 {
	namespace {
		constexpr float WaterLevel = 63.f;
		/** One turn on the length of the map, so that the waves fit where it repeats itself. */
		constexpr float Turn = 6.2831853f / 512.f;

		constexpr float NearClip = 0.02f;

		constexpr int NumWaves = 4;
		/** How often each wave goes up and down along x and y of the map. */
		constexpr float Turns[NumWaves][2] = {{25.f, 10.f}, {-20.f, 41.f}, {62.f, -38.f}, {-70.f, -86.f}};
		constexpr float Heights[NumWaves] = {.052f, .046f, .040f, .030f};

		/** The light treats them as if they were this much steeper, or one would hardly see it. */
		constexpr float Steeper = 1.7f;

		/** All of the bits from `first` to before `last`. */
		inline uint64_t Bits(int first, int last) {
			return first < last ? (~0ULL << first) & (~0ULL >> (64 - last)) : 0;
		}

		/** Between two colours. One of them can be missing. */
		inline uint32_t Between(uint32_t a, uint32_t b) {
			if (!a)
				return b;
			if (!b)
				return a;
			return (a & b) + (((a ^ b) & 0xfefefefeU) >> 1);
		}
	} // namespace

#pragma mark - Waves

	WaterWaves::WaterWaves(float time, bool moving) : middle(moving ? Middle : 0.f) {
		for (int i = 0; i < NumWaves; i++) {
			height[i] = moving ? Heights[i] : 0.f;
			alongX[i] = Turns[i][0] * Turn;
			alongY[i] = Turns[i][1] * Turn;
			// long waves are faster than short ones, but not by as much as they are longer
			const float speed = sqrtf(10.f * sqrtf(alongX[i] * alongX[i] + alongY[i] * alongY[i]));
			start[i] = fmodf(time * -speed, 6.2831853f);
		}
	}

	float WaterWaves::GetHeight(float x, float y) const {
		float sum = middle;
		for (int i = 0; i < NumWaves; i++)
			sum += height[i] * sinf(alongX[i] * x + alongY[i] * y + start[i]);
		return sum;
	}

#pragma mark - Where there is water

	void WaterArea::Find(const Camera &cam, const SurfaceMap &map, float now) {
		first = last = 0;
		if (!numParts)
			return;
		surface = &map;
		time = now;
		x = static_cast<int>(floorf(cam.x)) - Size / 2;
		y = static_cast<int>(floorf(cam.y)) - Size / 2;

		std::fill(blocks, blocks + Size, 0);
		int from = Size, to = 0;
		for (int i = 0; i < numParts; i++) {
			const int left = std::max(parts[i].x - x, 0), right = std::min<int>(parts[i].x + 16 - x, Size);
			const uint64_t bits = left < right ? Bits(left, right) : 0;
			const int start = std::max(parts[i].y - y, 0), end = std::min<int>(parts[i].y + 16 - y, Size);
			if (!bits || start >= end)
				continue;
			from = std::min(from, start);
			to = std::max(to, end);
			for (int row = start; row < end; row++)
				blocks[row] |= bits;
		}

		// A block can be seen if it is not on the other side of any edge of the picture. And the
		// GS has to be able to draw all of it. Each of these is: a * x + b * y + c >= 0
		const float scaleX = ViewW * .5f / cam.tanX, scaleY = ViewH * .5f / cam.tanY;
		const spades::Vector3 alongX = cam.Turn(spades::MakeVector3(1.f, 0.f, 0.f)),
		                      alongY = cam.Turn(spades::MakeVector3(0.f, 1.f, 0.f)),
		                      alongZ = cam.Turn(spades::MakeVector3(0.f, 0.f, 1.f));
		const float low = WaterLevel - cam.z, high = low - WaterWaves::Highest;
		struct Edge {
			float inverse, b, c;
		};
		enum { Visible, Safe, NumEdges = 5 };
		Edge edges[2][NumEdges];
		const auto set = [&](int i, float right, float down, float ahead, float offset, int kind) {
			const auto along = [&](const spades::Vector3 &v) {
				return v.x * right * scaleX + v.y * down * scaleY + v.z * ahead;
			};
			const float a = along(alongX), b = along(alongY), c = along(alongZ);
			Edge &e = edges[kind][i];
			// the corner of the block counts that is the furthest inside, or outside
			if (kind == Safe)
				e.c = std::min(a, 0.f) + std::min(b, 0.f) + std::min(c * low, c * high) + offset;
			else
				e.c = std::max(a, 0.f) + std::max(b, 0.f) + std::max(c * low, c * high) + offset;
			e.b = b;
			e.inverse = 1.f / (fabsf(a) > 1.e-3f ? a : 1.e-3f);
		};
		constexpr float HalfW = ViewW * .5f + 2.f, HalfH = ViewH * .5f + 2.f;
		constexpr float Margin = 1.05f, Limit = GuardBand / Margin;
		set(0, 1.f, 0.f, HalfW, 0.f, Visible);
		set(1, -1.f, 0.f, HalfW, 0.f, Visible);
		set(2, 0.f, 1.f, HalfH, 0.f, Visible);
		set(3, 0.f, -1.f, HalfH, 0.f, Visible);
		set(4, 0.f, 0.f, 1.f, -NearClip, Visible);
		// this is what `NeedsClipping` says
		set(0, 1.f, 0.f, Limit, 0.f, Safe);
		set(1, -1.f, 0.f, Limit, 0.f, Safe);
		set(2, 0.f, MostLines, Limit, 0.f, Safe);
		set(3, 0.f, -MostLines, Limit, 0.f, Safe);
		set(4, 0.f, 0.f, 1.f, -.5f * Margin, Safe);

		const float shiftX = static_cast<float>(x) - cam.x, shiftY = static_cast<float>(y) - cam.y;
		const uint8_t *const ground = map.Ground();
		uint64_t before = 0; // still water in the row before
		for (int row = from; row < to; row++) {
			still[row] = before | (before << 1);
			before = 0;
			uint64_t &bits = blocks[row];
			if (!bits)
				continue;
			const float fy = static_cast<float>(row) + shiftY;
			const float away = fy > 0.f ? fy : std::min(fy + 1.f, 0.f);
			const float wide = Reach * Reach - away * away;
			if (wide <= 0.f) {
				bits = 0;
				continue;
			}
			const float most = sqrtf(wide);
			// the blocks that are inside of all edges
			const auto inside = [&](int kind) {
				float left = -most, right = most;
				for (const Edge &e : edges[kind]) {
					const float at = (e.b * fy + e.c) * -e.inverse;
					if (e.inverse > 0.f)
						left = std::max(left, at);
					else
						right = std::min(right, at);
				}
				const int start = std::max(static_cast<int>(ceilf(left - shiftX)), 0),
				          end = std::min(static_cast<int>(floorf(right - shiftX)) + 1,
				                         static_cast<int>(Size));
				return Bits(start, end);
			};
			bits &= inside(Visible);
			if (!bits)
				continue;
			close[row] = ~inside(Safe);

			// where one block more could be water that stays as it is
			const uint32_t lineY = SurfaceMap::GroundY(y + row), cellY = SurfaceMap::IndexY(y + row);
			const uint64_t near = (bits | (bits << 1) | (bits >> 1)) & (~0ULL >> (64 - Size));
			uint64_t open = 0, found = 0;
			for (int i = -(x & 7); i < Size; i += 8) {
				const uint64_t some = i < 0 ? 0xffULL >> -i : 0xffULL << i;
				if (!(near & some))
					continue;
				// a block of the map is one byte of this
				const uint8_t *const line = ground + SurfaceMap::GroundX(x + i) + lineY;
				if (*reinterpret_cast<const uint64_t *>(line) == 0x3f3f3f3f3f3f3f3fULL) {
					found |= some;
					continue;
				}
				for (int k = std::max(-i, 0); k < 8 && i + k < Size; k++)
					found |= static_cast<uint64_t>(line[k] == 63) << (i + k);
			}
			found &= near;
			const uint32_t *const cells = map.Cells();
			for (uint64_t left = found; left; left &= left - 1) {
				const int i = CountTrailingZeros(left);
				if (SurfaceMap::Top(cells[SurfaceMap::IndexX(x + i) + cellY]) == 63)
					open |= left & (0 - left);
			}
			bits &= open;
			close[row] &= bits;
			before = found & ~open;
			still[row] |= before | (before << 1);
		}
		still[to] = before | (before << 1);
		first = from;
		last = to;
		while (first < last && !blocks[first])
			first++;
		while (first < last && !blocks[last - 1])
			last--;
	}

#pragma mark - Drawing

	WaterView::WaterView(const WaterArea &area, const Camera &cam, const Atmosphere &atmosphere,
	                     float width, float height, float corner, float depth)
	    : middle(WaterWaves::Middle - WaterWaves::Lowest), unused(0.f), depth(depth), brightest(255.f),
	      above(WaterLevel - WaterWaves::Lowest - cam.z), slope(2.f), most(1.f - .02f * .9f),
	      lost(.98f * .9f), steps(atmosphere.GetStepsPerBlock()), alpha(128.f * WaterArea::Reach / 8.f),
	      fade(-128.f / 8.f), opaque(128.f), seen(atmosphere.GetFogTable()), area(area), cam(cam),
	      scaleX(width * 8.f / cam.tanX), scaleY(height * 8.f / cam.tanY),
	      middleX((corner + width * .5f) * 16.f), middleY((corner + height * .5f) * 16.f) {
		for (int i = 0; i < 3; i++) {
			const spades::Vector3 v = cam.Turn(
			  spades::MakeVector3(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f));
			axes[i][0] = v.x * scaleX + v.z * middleX;
			axes[i][1] = v.y * scaleY + v.z * middleY;
			axes[i][2] = 0.f;
			axes[i][3] = v.z;
		}
		const WaterWaves waves(area.time);
		for (int i = 0; i < NumWaves; i++) {
			this->height[i] = waves.height[i];
			slopes[i][0] = waves.height[i] * waves.alongX[i] * Steeper;
			slopes[i][1] = waves.height[i] * waves.alongY[i] * Steeper;
			slopes[i][2] = slopes[i][3] = 0.f;
			turnX[0][i] = sinf(waves.alongX[i]);
			turnX[1][i] = cosf(waves.alongX[i]);
			turnY[0][i] = sinf(waves.alongY[i]);
			turnY[1][i] = cosf(waves.alongY[i]);
		}
		fog[0] = static_cast<float>(atmosphere.fogColor.x);
		fog[1] = static_cast<float>(atmosphere.fogColor.y);
		fog[2] = static_cast<float>(atmosphere.fogColor.z);
		fog[3] = 0.f;
	}

	void WaterView::MakeCorners(float x, float y, const float (&sine)[4], const float (&cosine)[4],
	                            const uint32_t *colors, int count, Vertex *out) const {
#if PS2_VU0
		asm volatile("lqc2     $vf4, 0x00(%0)\n" // axes
		             "lqc2     $vf5, 0x10(%0)\n"
		             "lqc2     $vf6, 0x20(%0)\n"
		             "lqc2     $vf7, 0x30(%0)\n" // middle, -, depth, brightest
		             "lqc2     $vf8, 0x40(%0)\n" // height
		             "lqc2     $vf9, 0x50(%0)\n" // slopes
		             "lqc2     $vf10, 0x60(%0)\n"
		             "lqc2     $vf29, 0x70(%0)\n"
		             "lqc2     $vf30, 0x80(%0)\n"
		             "lqc2     $vf11, 0x90(%0)\n" // sine and cosine for one block
		             "lqc2     $vf12, 0xa0(%0)\n"
		             "lqc2     $vf13, 0xd0(%0)\n" // fog
		             "lqc2     $vf14, 0xe0(%0)\n" // above, slope, most, lost
		             "lqc2     $vf15, 0xf0(%0)\n" // steps, alpha, fade, opaque
		             "lqc2     $vf1, 0x00(%1)\n"
		             "lqc2     $vf2, 0x00(%2)\n"
		             "mfc1     $8, %3\n"
		             "mfc1     $9, %4\n"
		             "pextlw   $8, $9, $8\n"
		             "qmtc2    $8, $vf3\n" // x, y, and then how far below the eye
		             "vsub.xyzw    $vf23, $vf0, $vf0\n"
		             :
		             : "r"(this), "r"(sine), "r"(cosine), "f"(x), "f"(y)
		             : "$8", "$9", "memory");
		static_assert(offsetof(WaterView, height) == 0x40 && offsetof(WaterView, slopes) == 0x50 &&
		                offsetof(WaterView, turnX) == 0x90 && offsetof(WaterView, fog) == 0xd0 &&
		                offsetof(WaterView, steps) == 0xf0,
		              "the numbers above");
		for (const uint32_t *const end = colors + count; colors != end; colors++, out++)
			asm volatile("lwu      $8, 0(%0)\n"
			             "vmul.xyzw    $vf17, $vf1, $vf8\n"
			             "pextlb   $8, $0, $8\n"
			             "vmulax.xy    $ACC, $vf9, $vf2x\n"
			             "pextlh   $8, $0, $8\n"
			             "vmadday.xy   $ACC, $vf10, $vf2y\n"
			             "vmaddaz.xy   $ACC, $vf29, $vf2z\n"
			             "vmaddw.xy    $vf18, $vf30, $vf2w\n" // how steep
			             "qmtc2    $8, $vf16\n"
			             "vaddy.x      $vf17, $vf17, $vf17y\n"
			             "vaddw.z      $vf17, $vf17, $vf17w\n"
			             "vitof0.xyzw  $vf16, $vf16\n" // the colour, and whether it moves
			             "vmula.xyzw   $ACC, $vf1, $vf12\n"
			             "vmadd.xyzw   $vf20, $vf2, $vf11\n"
			             "vaddz.x      $vf17, $vf17, $vf17z\n" // how high
			             "vmula.xyzw   $ACC, $vf2, $vf12\n"
			             "vmsub.xyzw   $vf2, $vf1, $vf11\n"
			             "vmulw.xy     $vf18, $vf18, $vf16w\n"
			             "vadd.x       $vf17, $vf17, $vf7\n"
			             "vmove.xyzw   $vf1, $vf20\n"
			             "vmulax.xyw   $ACC, $vf4, $vf3x\n"
			             "vmul.xy      $vf22, $vf18, $vf3\n"
			             "vmulw.x      $vf17, $vf17, $vf16w\n"
			             "vmuly.y      $vf25, $vf14, $vf18y\n"
			             "vmadday.xyw  $ACC, $vf5, $vf3y\n"
			             "vaddy.x      $vf22, $vf22, $vf22y\n"
			             "vsub.x       $vf17, $vf14, $vf17\n"
			             "vaddw.y      $vf25, $vf25, $vf0w\n" // the light
			             "vnop\n"
			             "vnop\n"
			             "vaddx.z      $vf3, $vf0, $vf17x\n"
			             "vmuly.xyz    $vf16, $vf16, $vf25y\n"
			             "vnop\n"
			             "vnop\n"
			             "vmaddz.xyw   $vf20, $vf6, $vf3z\n" // where in the picture
			             "vmul.xyz     $vf21, $vf3, $vf3\n"
			             "vaddz.x      $vf22, $vf22, $vf3z\n"
			             "vsub.xyz     $vf16, $vf16, $vf13\n"
			             "vdiv     $Q, $vf0w, $vf20w\n"
			             "vaddy.x      $vf21, $vf21, $vf21y\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "vaddx.z      $vf21, $vf21, $vf21x\n"
			             "vwaitq\n"
			             "vmulq.xy     $vf23, $vf20, $Q\n"
			             "vmulq.z      $vf23, $vf7, $Q\n"
			             "vrsqrt   $Q, $vf0w, $vf21z\n"
			             "vnop\n"
			             "vnop\n"
			             "vftoi0.xyz   $vf23, $vf23\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "qmfc2    $9, $vf23\n"
			             "ppach    $9, $0, $9\n"
			             "sd       $9, 0x08(%1)\n"
			             "vwaitq\n"
			             "vmulq.x      $vf22, $vf22, $Q\n"
			             "vsqrt    $Q, $vf21x\n" // how far away, on the map
			             "vnop\n"
			             "vnop\n"
			             "vmaxx.x      $vf22, $vf22, $vf0x\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "vsubx.w      $vf22, $vf0, $vf22x\n"
			             "vwaitq\n"
			             "vmulq.xz     $vf26, $vf15, $Q\n"
			             "vnop\n"
			             "vmul.w       $vf24, $vf22, $vf22\n"
			             "vnop\n"
			             "vaddy.z      $vf26, $vf26, $vf15y\n"
			             "vftoi0.x     $vf26, $vf26\n"
			             "vmul.w       $vf24, $vf24, $vf24\n"
			             "vnop\n"
			             "vminiw.z     $vf26, $vf26, $vf15w\n"
			             "qmfc2    $10, $vf26\n"
			             "vmul.w       $vf24, $vf24, $vf22\n"
			             "sll      $10, $10, 4\n"
			             "vmaxx.z      $vf26, $vf26, $vf0x\n"
			             "addu     $10, $10, %2\n"
			             "lqc2     $vf27, 0x00($10)\n"
			             "vmulw.w      $vf24, $vf14, $vf24w\n"
			             "vaddw.x      $vf3, $vf3, $vf0w\n"
			             "vnop\n"
			             "vmulz.w      $vf28, $vf0, $vf26z\n"
			             "vsubw.z      $vf24, $vf14, $vf24w\n"
			             "vmulaw.xyz   $ACC, $vf13, $vf0w\n"
			             "vnop\n"
			             "vnop\n"
			             "vmulz.xyz    $vf16, $vf16, $vf24z\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "vmadd.xyz    $vf28, $vf16, $vf27\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "vminiw.xyz   $vf28, $vf28, $vf7w\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "vftoi0.xyzw  $vf28, $vf28\n"
			             "vnop\n"
			             "vnop\n"
			             "vnop\n"
			             "qmfc2    $8, $vf28\n"
			             "ppach    $8, $0, $8\n"
			             "ppacb    $8, $0, $8\n"
			             "sd       $8, 0x00(%1)\n"
			             :
			             : "r"(colors), "r"(out), "r"(seen)
			             : "$8", "$9", "$10", "memory");
#else
		float s[4], c[4];
		std::copy(sine, sine + 4, s);
		std::copy(cosine, cosine + 4, c);
		for (const uint32_t *const end = colors + count; colors != end; colors++, out++, x += 1.f) {
			float h = 0.f, gx = 0.f, gy = 0.f;
			for (int i = 0; i < NumWaves; i++) {
				h += s[i] * height[i];
				gx += c[i] * slopes[i][0];
				gy += c[i] * slopes[i][1];
				const float next = s[i] * turnX[1][i] + c[i] * turnX[0][i];
				c[i] = c[i] * turnX[1][i] - s[i] * turnX[0][i];
				s[i] = next;
			}
			const float moving = static_cast<float>(*colors >> 24);
			gx *= moving;
			gy *= moving;

			const float down = above - (h + middle) * moving;
			const float ahead = axes[0][3] * x + axes[1][3] * y + axes[2][3] * down;
			const float q = 1.f / ahead;
			const auto place = [&](int i) {
				return static_cast<uint64_t>(
				  static_cast<int>((axes[0][i] * x + axes[1][i] * y + axes[2][i] * down) * q));
			};
			out->place = place(0) | (place(1) << 16) |
			             (static_cast<uint64_t>(static_cast<int>(depth * q)) << 32);

			const float flat = x * x + y * y, distance = sqrtf(flat);
			// Schlick's approximation of how much of the sky water reflects
			const float straight = (gx * x + gy * y + down) / sqrtf(flat + down * down);
			const float slant = 1.f - std::max(straight, 0.f), squared = slant * slant;
			const float inside = most - lost * (squared * squared * slant);
			const Atmosphere::Seen &air = seen[static_cast<int>(distance * steps)];
			const float light = 1.f + slope * gy;
			const auto part = [&](int i, float kept) {
				const float own = static_cast<float>((*colors >> (i * 8)) & 255U) * light;
				const float v = fog[i] + (own - fog[i]) * (kept * inside);
				return static_cast<uint64_t>(std::max(0.f, std::min(v, brightest))) << (i * 8);
			};
			const float cover = std::max(0.f, std::min(alpha + distance * fade, opaque));
			out->color = part(0, air.r) | part(1, air.g) | part(2, air.b) |
			             (static_cast<uint64_t>(cover) << 24);
		}
#endif
	}

	uint64_t *WaterView::DrawClose(const Head &head, uint64_t *out, const WaterWaves &waves,
	                               int column, int row, const Vertex *(&corners)[2]) const {
		Corner at[2][2];
		for (int j = 0; j < 2; j++)
			for (int i = 0; i < 2; i++) {
				const float x = static_cast<float>(area.x + column + i),
				            y = static_cast<float>(area.y + row + j);
				const float height = (area.still[row + j] >> (column + i)) & 1 ? WaterWaves::Lowest
				                                                               : waves.GetHeight(x, y);
				const spades::Vector3 v = cam.ToView(spades::MakeVector3(x, y, WaterLevel - height));
				at[j][i] = {v.x, v.y, v.z, 0.f, 0.f};
			}
		const ViewClipper clipper(cam, NearClip);
		for (int j = 0; j < 2; j++) {
			// the same two triangles as in a strip, which have the colour of their last corner
			Corner polygon[MaxClipped] = {at[j][j], at[1][0], at[0][1]};
			const int count = clipper.Clip(polygon, 3);
			if (count < 3)
				continue;
			const uint64_t color = corners[j][1].color;
			Head &here = *reinterpret_cast<Head *>(out);
			here = head;
			here.words[4] += count;
			out += 6;
			for (int i = 0; i < count; i++) {
				// from both ends of the polygon to the opposite side
				const Corner &c = polygon[i & 1 ? count - 1 - i / 2 : i / 2];
				const float q = 1.f / c.ahead;
				const auto whole = [](float v) { return static_cast<uint32_t>(static_cast<int>(v)); };
				*out++ = color;
				*out++ = whole(c.right * q * scaleX + middleX) |
				         (whole(c.down * q * scaleY + middleY) << 16) |
				         (static_cast<uint64_t>(whole(std::min(depth * q, 65535.f))) << 32);
			}
		}
		return out;
	}

	uint64_t *WaterView::Draw(const Head &head, uint64_t *out, const uint64_t *limit) const {
		constexpr int Size = WaterArea::Size;
		if (area.first >= area.last)
			return out;
		const WaterWaves waves(area.time);
		const float shiftX = static_cast<float>(area.x) - cam.x,
		            shiftY = static_cast<float>(area.y) - cam.y;

		// The waves at the first corner of every row, and what each block along x adds.
		alignas(16) float sine[4], cosine[4], alongX[Size + 1][2][4];
		for (int i = 0; i < NumWaves; i++) {
			const float angle = waves.start[i] + waves.alongX[i] * static_cast<float>(area.x & 511) +
			                    waves.alongY[i] * static_cast<float>((area.y + area.first) & 511);
			sine[i] = sinf(angle);
			cosine[i] = cosf(angle);
			alongX[0][0][i] = 0.f;
			alongX[0][1][i] = 1.f;
		}
		for (int k = 0; k < Size; k++)
			for (int i = 0; i < NumWaves; i++) {
				alongX[k + 1][0][i] = alongX[k][0][i] * turnX[1][i] + alongX[k][1][i] * turnX[0][i];
				alongX[k + 1][1][i] = alongX[k][1][i] * turnX[1][i] - alongX[k][0][i] * turnX[0][i];
			}

		alignas(16) Vertex corners[2][Size + 1];
		uint32_t colors[2][Size];
		const uint32_t *const cells = area.surface->Cells();
		uint64_t before = 0;
		for (int row = area.first; row <= area.last; row++) {
			const uint64_t bits = row < area.last ? area.blocks[row] : 0;
			uint32_t *const above = colors[row & 1], *const below = colors[~row & 1];
			if (bits) {
				const uint32_t cellY = SurfaceMap::IndexY(area.y + row);
				for (uint64_t left = bits; left; left &= left - 1) {
					const int i = CountTrailingZeros(left);
					below[i] = (cells[SurfaceMap::IndexX(area.x + i) + cellY] & SurfaceMap::ColorMask) |
					           0x01000000U;
				}
			}

			// the corners between that row and the one before
			const uint64_t both = before | bits;
			uint64_t left = both | (both << 1);
			while (left) {
				const int from = CountTrailingZeros(left);
				const uint64_t rest = ~(left >> from);
				const int to = from + CountTrailingZeros(rest);
				left &= ~Bits(from, to);
				uint32_t mixed[Size + 1], last = 0;
				const uint64_t still = area.still[row];
				for (int i = from; i < to; i++) {
					uint32_t next = 0;
					if (i < Size)
						next = Between((before >> i) & 1 ? above[i] : 0, (bits >> i) & 1 ? below[i] : 0);
					mixed[i] = Between(last, next);
					if ((still >> i) & 1)
						mixed[i] &= SurfaceMap::ColorMask;
					last = next;
				}
				alignas(16) float s[4], c[4];
				for (int i = 0; i < NumWaves; i++) {
					s[i] = sine[i] * alongX[from][1][i] + cosine[i] * alongX[from][0][i];
					c[i] = cosine[i] * alongX[from][1][i] - sine[i] * alongX[from][0][i];
				}
				MakeCorners(static_cast<float>(from) + shiftX, static_cast<float>(row) + shiftY, s, c,
				            mixed + from, to - from, corners[row & 1] + from);
			}

			// and the strips of the row before
			const uint64_t near = before ? area.close[row - 1] : 0;
			for (left = near; left; left &= left - 1) {
				if (limit - out < 2 * (6 + 2 * MaxClipped))
					return out;
				const int i = CountTrailingZeros(left);
				const Vertex *both[2] = {corners[~row & 1] + i, corners[row & 1] + i};
				out = DrawClose(head, out, waves, i, row - 1, both);
			}
			for (left = before & ~near; left;) {
				const int from = CountTrailingZeros(left);
				const int to = from + CountTrailingZeros(~(left >> from));
				left &= ~Bits(from, to);
				const int count = (to - from + 1) * 2;
				if (limit - out < count * 2 + 8)
					return out;
				Head &here = *reinterpret_cast<Head *>(out);
				here = head;
				here.words[4] += count;
				out += 6;
				Vertex *strip = reinterpret_cast<Vertex *>(out);
				const Vertex *a = corners[~row & 1] + from, *b = corners[row & 1] + from;
				for (int i = from; i <= to; i++, strip += 2) {
					strip[0] = *a++;
					strip[1] = *b++;
				}
				out += count * 2;
			}
			before = bits;
			for (int i = 0; i < NumWaves; i++) {
				const float next = sine[i] * turnY[1][i] + cosine[i] * turnY[0][i];
				cosine[i] = cosine[i] * turnY[1][i] - sine[i] * turnY[0][i];
				sine[i] = next;
			}
		}
		return out;
	}
} // namespace ps2
