// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "grass.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "surface_map.h"
#include "vu0.h"

namespace ps2 {
	namespace {
		/** The closest that a blade may be, so that its tip cannot be behind the eye. */
		constexpr float NearClip = .9f;
		constexpr float HalfWidth = .055f;
		/** The tips stay so far below the eye. */
		constexpr float BelowEye = .3f;
		/** Of the numbers in a `GrassBlade`, in blocks. */
		constexpr float Unit = 1.f / 64.f;

		/** Any number, but always the same one for a place. */
		inline uint32_t Hash(uint32_t v) {
			v = (v ^ 61U) ^ (v >> 16);
			v += v << 3;
			v ^= v >> 4;
			v *= 0x27d4eb2dU;
			return v ^ (v >> 15);
		}

		/** Is it green enough for something to grow there? */
		inline bool IsGreen(uint32_t color) {
			const int r = color & 255U, g = (color >> 8) & 255U, b = (color >> 16) & 255U;
			return g > 24 && g * 16 > r * 17 && g * 4 > b * 5;
		}
	} // namespace

#pragma mark - Where it grows

	Grass::Grass() : patches(new Patch[PerSide * PerSide]) {
		for (int i = 0; i < PerSide * PerSide; i++)
			patches[i].x = -1;
	}

	void Grass::Make(Patch &patch, const SurfaceMap &surface) {
		std::memcpy(patch.cells,
		            surface.Cells() + SurfaceMap::IndexX(patch.x) + SurfaceMap::IndexY(patch.y),
		            sizeof(patch.cells));
		patch.count = 0;
		int highest = 64, lowest = 0;
		uint8_t green[Size * Size];
		int numGreen = 0;
		// the order is a mixture, for when only some of the blades are shown
		static constexpr uint8_t Order[Size * Size] = {5, 15, 0, 10, 7, 13, 2, 8, 1, 11, 4, 14, 3, 9, 6, 12};
		for (const uint8_t i : Order) {
			const int x = patch.x + (i & 3), y = patch.y + (i >> 2);
			const uint32_t cell = surface.At(x, y);
			const int top = SurfaceMap::Top(cell);
			if (top >= 63 || (cell & SurfaceMap::Complex) || !IsGreen(cell))
				continue;
			// not on walls or roofs
			const auto isClose = [&](int nx, int ny) {
				const int other = SurfaceMap::Top(surface.At(nx, ny));
				return other >= top - 1 && other <= top + 1;
			};
			if (!isClose(x - 1, y) || !isClose(x + 1, y) || !isClose(x, y - 1) || !isClose(x, y + 1))
				continue;
			green[numGreen++] = i;
			highest = std::min(highest, top);
			lowest = std::max(lowest, top);
		}
		patch.top = static_cast<float>(highest) - Highest;
		patch.bottom = static_cast<float>(lowest);
		for (int k = 0; k < PerBlock; k++)
			for (int j = 0; j < numGreen; j++) {
				const int i = green[j];
				const uint32_t cell = surface.At(patch.x + (i & 3), patch.y + (i >> 2));
				const uint32_t any =
				  Hash(static_cast<uint32_t>((patch.x + (i & 3)) + (patch.y + (i >> 2)) * 512 + k * 512 * 512));
				const auto part = [any](int shift) { return static_cast<float>((any >> shift) & 63U) / 63.f; };
				GrassBlade &blade = patch.blades[patch.count++];
				blade.x = static_cast<uint8_t>((i & 3) * 64 + 3 + part(0) * 58.f);
				blade.y = static_cast<uint8_t>((i >> 2) * 64 + 3 + part(6) * 58.f);
				blade.z = static_cast<uint8_t>(SurfaceMap::Top(cell));
				blade.height = static_cast<uint8_t>(Highest * 64.f * (.5f + .5f * part(12)));
				blade.share = static_cast<uint8_t>(part(18) * 255.f);
				// some are lighter than others
				const float light = .86f + .28f * part(24);
				const auto color = [&](int shift, float most) {
					return static_cast<uint8_t>(
					  std::min(static_cast<float>((cell >> shift) & 255U) * light, most));
				};
				blade.r = color(0, 190.f);
				blade.g = color(8, 190.f);
				blade.b = color(16, 190.f);
			}
	}

	void Grass::AddPart(const Camera &cam, const SurfaceMap &surface, int x0, int y0, float plenty) {
		for (int y = y0; y < y0 + 16; y += Size)
			for (int x = x0; x < x0 + 16; x += Size) {
				const float left = static_cast<float>(x) - cam.x, front = static_cast<float>(y) - cam.y;
				const float dx = std::max(std::max(left, -left - +Size), 0.f),
				            dy = std::max(std::max(front, -front - +Size), 0.f);
				const float away = dx * dx + dy * dy;
				if (away >= +Reach * +Reach)
					continue;
				Patch &patch = patches[((x / Size) & (PerSide - 1)) + ((y / Size) & (PerSide - 1)) * PerSide];
				const int mapX = x & 511, mapY = y & 511;
				if (patch.x != mapX || patch.y != mapY) {
					if (!toMake)
						continue;
					toMake--;
					patch.x = mapX;
					patch.y = mapY;
					Make(patch, surface);
				}

				// a ball around it
				const float half = (patch.bottom - patch.top) * .5f;
				const spades::Vector3 v = cam.Turn(
				  spades::MakeVector3(left + 2.f, front + 2.f, patch.top + half - cam.z));
				const float radius = 2.83f + half;
				if (v.z < -radius || fabsf(v.x) > v.z * cam.tanX + radius * (1.f + cam.tanX) ||
				    fabsf(v.y) > v.z * cam.tanY + radius * (1.f + cam.tanY))
					continue;
				// has a block changed?
				const uint64_t *const now = reinterpret_cast<const uint64_t *>(
				                 surface.Cells() + SurfaceMap::IndexX(mapX) + SurfaceMap::IndexY(mapY)),
				               *const then = reinterpret_cast<const uint64_t *>(patch.cells);
				uint64_t change = 0;
				for (int i = 0; i < Size * Size / 2; i++)
					change |= now[i] ^ then[i];
				if (change)
					Make(patch, surface);
				if (!patch.count)
					continue;
				// fewer of them far away, where they are close together in the picture
				const float share = std::min(1.f, 1.25f - sqrtf(away) * (.85f / Reach)) * plenty;
				const int count = static_cast<int>(static_cast<float>(patch.count) * share + .5f);
				if (count > 0)
					shown.push_back({&patch, static_cast<float>(x), static_cast<float>(y), count});
			}
	}

#pragma mark - Drawing

	GrassView::GrassView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
	                     float corner, float depth)
	    : DotView(cam, atmosphere, width, height, corner, depth, 65535.f), wide{},
	      atmosphere(atmosphere) {
		origin[2] = origin[3] - NearClip * 2.f;
		wide[0] = HalfWidth * size[0];
	}

	uint64_t *GrassView::DrawPatch(const GrassBlade *blades, int count, const Around &around,
	                               uint64_t *out) const {
#if PS2_VU0
		alignas(16) static const int Opaque[4] = {0, 0, 0, 0x80};
		static_assert(offsetof(Around, origin) == 0x20 && offsetof(Around, x) == 0x30 &&
		                offsetof(Around, wind) == 0x40 && offsetof(Around, more) == 0x50 &&
		                offsetof(Around, fog) == 0x60 && offsetof(Around, above) == 0x80,
		              "the numbers below");
		asm volatile("lqc2     $vf10, 0x00(%1)\n"
		             "lqc2     $vf11, 0x10(%1)\n"
		             "lqc2     $vf12, 0x20(%0)\n"
		             "lqc2     $vf13, 0x20(%1)\n" // the patch in the picture
		             "lqc2     $vf14, 0x40(%0)\n" // scale
		             "lqc2     $vf15, 0x50(%0)\n" // middle
		             "lqc2     $vf16, 0x00(%2)\n" // half the width
		             "lqc2     $vf17, 0x30(%1)\n" // from the eye, reach, fade
		             "lqc2     $vf18, 0x40(%1)\n" // wind, -, limit, whole
		             "lqc2     $vf19, 0x50(%1)\n" // more
		             "lqc2     $vf20, 0x60(%1)\n" // fog
		             "lqc2     $vf21, 0x70(%1)\n" // below
		             "lqc2     $vf22, 0x80(%1)\n" // above
		             "lqc2     $vf8, 0x00(%3)\n"
		             "lqc2     $vf9, 0x00(%3)\n"
		             "vsub.xyzw    $vf7, $vf0, $vf0\n"
		             "vsub.xyzw    $vf26, $vf0, $vf0\n"
		             "vsub.xyzw    $vf27, $vf0, $vf0\n"
		             "vsub.xyzw    $vf30, $vf0, $vf0\n"
		             :
		             : "r"(this), "r"(&around), "r"(wide), "r"(Opaque)
		             : "memory");
		for (const GrassBlade *b = blades, *const end = blades + count; b != end; b++) {
			int outside;
			asm volatile("ld       $8, 0x00(%1)\n"
			             "pref     0, 0x40(%1)\n"
			             "pextlb   $8, $0, $8\n"
			             "pextlh   $9, $0, $8\n"
			             "pextuh   $8, $0, $8\n"
			             "qmtc2    $9, $vf1\n" // place, height
			             "qmtc2    $8, $vf2\n" // colour, share
			             "vitof0.xyzw  $vf1, $vf1\n"
			             "vitof0.xyzw  $vf2, $vf2\n"
			             "vmulaw.xyzw  $ACC, $vf13, $vf0w\n"
			             "vmaddax.xyzw $ACC, $vf10, $vf1x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf1y\n"
			             "vmaddz.xyzw  $vf3, $vf12, $vf1z\n" // where in the picture
			             "vadd.xy      $vf4, $vf1, $vf17\n"
			             "vsub.z       $vf5, $vf1, $vf18\n"
			             "vmulaw.xyz   $ACC, $vf20, $vf0w\n"
			             "vclipw.xyz   $vf3, $vf3w\n"
			             "vdiv     $Q, $vf0w, $vf3w\n"
			             "vmul.xy      $vf4, $vf4, $vf4\n"
			             "vmadd.xyz    $vf8, $vf2, $vf21\n"
			             "vmadd.xyz    $vf9, $vf2, $vf22\n"
			             "vnop\n"
			             "vaddy.x      $vf4, $vf4, $vf4y\n" // the square of how far away it is
			             "cfc2     %0, $vi18\n"
			             : "=r"(outside)
			             : "r"(b)
			             : "$8", "$9");
			if (outside & 0x3f)
				continue;
			asm volatile("vftoi0.xyz   $vf8, $vf8\n"
			             "vftoi0.xyz   $vf9, $vf9\n"
			             "vsubx.z      $vf4, $vf17, $vf4x\n"
			             "vwaitq\n"
			             "vmulq.xyz    $vf6, $vf14, $Q\n"
			             "vmulq.x      $vf7, $vf16, $Q\n"
			             "vmulaw.xy    $ACC, $vf15, $vf0w\n"
			             "vmulw.z      $vf4, $vf4, $vf17w\n"
			             "vmadd.xy     $vf23, $vf3, $vf6\n"
			             "vaddz.z      $vf23, $vf0, $vf6z\n"
			             "qmfc2    $8, $vf8\n"
			             "qmfc2    $9, $vf9\n"
			             "vminiw.z     $vf4, $vf4, $vf18w\n"
			             "ppach    $8, $9, $8\n"
			             "vsub.xyz     $vf26, $vf23, $vf7\n"
			             "vadd.xyz     $vf27, $vf23, $vf7\n"
			             "ppacb    $8, $0, $8\n"
			             "vmulz.w      $vf1, $vf1, $vf4z\n"
			             "pextlw   $8, $0, $8\n"
			             "vftoi0.xyz   $vf26, $vf26\n"
			             "vftoi0.xyz   $vf27, $vf27\n"
			             "sd       $8, 0x00(%0)\n" // the colour at the ground
			             "vminiz.w     $vf1, $vf1, $vf5z\n"
			             "pcpyud   $8, $8, $8\n"
			             "vmulaw.x     $ACC, $vf18, $vf0w\n"
			             "qmfc2    $10, $vf26\n"
			             "vmaxx.w      $vf1, $vf1, $vf0x\n" // how high it is
			             "qmfc2    $11, $vf27\n"
			             "vmaddw.x     $vf25, $vf19, $vf2w\n"
			             "sd       $8, 0x18(%0)\n" // the colour of the tip
			             "vmulaw.xyw   $ACC, $vf3, $vf0w\n"
			             "ppach    $10, $11, $10\n"
			             "vmsubw.xyw   $vf24, $vf12, $vf1w\n"
			             "sd       $10, 0x08(%0)\n"
			             "pcpyud   $10, $10, $10\n"
			             "sd       $10, 0x10(%0)\n"
			             "vdiv     $Q, $vf0w, $vf24w\n"
			             "vmulaw.xy    $ACC, $vf15, $vf0w\n"
			             "vwaitq\n"
			             "vmulq.xyz    $vf6, $vf14, $Q\n"
			             "vmulq.x      $vf25, $vf25, $Q\n"
			             "vmadd.xy     $vf30, $vf24, $vf6\n"
			             "vaddz.z      $vf30, $vf0, $vf6z\n"
			             "vadd.x       $vf30, $vf30, $vf25\n"
			             "vftoi0.xyz   $vf30, $vf30\n"
			             "qmfc2    $8, $vf30\n"
			             "ppach    $8, $0, $8\n"
			             "sd       $8, 0x20(%0)\n"
			             :
			             : "r"(out)
			             : "$8", "$9", "$10", "$11", "memory");
			out += Words;
		}
#else
		for (const GrassBlade *b = blades, *const end = blades + count; b != end; b++) {
			float at[4], tip[4];
			for (int i = 0; i < 4; i++)
				at[i] = around.origin[i] + around.axes[0][i] * b->x + around.axes[1][i] * b->y +
				        axes[2][i] * b->z;
			if (at[2] < -at[3] || fabsf(at[0]) > at[3] || fabsf(at[1]) > at[3])
				continue;
			const float x = b->x + around.x, y = b->y + around.y;
			const float grown =
			  b->height * std::min((around.reach - (x * x + y * y)) * around.fade, around.whole);
			const float height = std::max(std::min(grown, b->z - around.limit), 0.f);
			for (int i = 0; i < 4; i++)
				tip[i] = at[i] - axes[2][i] * height;
			const float q = 1.f / at[3], tipQ = 1.f / tip[3];
			const auto pack = [](float px, float py, float pz) {
				return static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int>(px)) |
				                             (static_cast<uint32_t>(static_cast<int>(py)) << 16)) |
				       (static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int>(pz))) << 32);
			};
			const auto color = [&](const float (&kept)[4]) {
				return static_cast<uint64_t>(static_cast<uint32_t>(around.fog[0] + b->r * kept[0]) |
				                             (static_cast<uint32_t>(around.fog[1] + b->g * kept[1]) << 8) |
				                             (static_cast<uint32_t>(around.fog[2] + b->b * kept[2]) << 16) |
				                             0x80000000U);
			};
			const float px = middle[0] + at[0] * scale[0] * q, py = middle[1] + at[1] * scale[1] * q;
			out[0] = color(around.below);
			out[1] = pack(px - wide[0] * q, py, scale[2] * q);
			out[2] = pack(px + wide[0] * q, py, scale[2] * q);
			out[3] = color(around.above);
			out[4] = pack(middle[0] + tip[0] * scale[0] * tipQ + (around.wind + around.more * b->share) * tipQ,
			              middle[1] + tip[1] * scale[1] * tipQ, scale[2] * tipQ);
			out += Words;
		}
#endif
		return out;
	}

	int GrassView::Draw(const Grass &grass, uint64_t *out, int room) const {
		const uint64_t *const start = out;
		for (const Grass::Shown &s : grass.GetShown()) {
			const int count = std::min(s.count, room - static_cast<int>(out - start) / Words);
			if (count <= 0)
				break;
			Around a = {};
			for (int i = 0; i < 4; i++) {
				a.axes[0][i] = axes[0][i] * Unit;
				a.axes[1][i] = axes[1][i] * Unit;
				a.origin[i] = origin[i] + axes[0][i] * s.x + axes[1][i] * s.y;
			}
			const float x = s.x - eye[0], y = s.y - eye[1];
			a.x = x / Unit;
			a.y = y / Unit;
			a.reach = (+Grass::Reach * +Grass::Reach) / (Unit * Unit);
			a.whole = Unit;
			a.fade = Unit * Unit * Unit / 70.f;
			// Two winds that come and go. They get to the next patch a little later.
			const float phase = (s.x * .9f + s.y * .55f) * .4f, time = grass.GetTime();
			const float first = sinf(time * 1.9f - phase) * .06f + .03f,
			            second = sinf(time * 2.9f - phase * 1.7f + 1.f) * .07f - .03f;
			a.limit = eye[2] + BelowEye;
			a.wind = first * size[0];
			a.more = (second - first) * size[0] / 255.f;
			const float dx = x + 2.f, dy = y + 2.f;
			const Atmosphere::Seen &air = atmosphere.GetFog(sqrtf(dx * dx + dy * dy));
			const float kept[3] = {air.r, air.g, air.b};
			for (int i = 0; i < 3; i++) {
				a.fog[i] = fog[i] * (1.f - kept[i]);
				a.below[i] = kept[i] * .84f;
				a.above[i] = kept[i] * 1.3f;
			}
			out = DrawPatch(s.patch->blades, count, a, out);
		}
		return static_cast<int>(out - start) / Words;
	}
} // namespace ps2
