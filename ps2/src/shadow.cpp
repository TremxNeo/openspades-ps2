// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "shadow.h"

#include <algorithm>
#include <cmath>

#include "bits.h"
#include "vu0.h"
#include "water.h"

using spades::MakeVector3;
using spades::Matrix4;
using spades::Vector3;

namespace ps2 {
	Shadow::Shadow(const SurfaceMap &surface, Vector3 eye, float distance)
	    : surface(surface), eye(eye), distance(distance),
	      partsPerModel(distance < 6.f ? 6 : distance < 16.f ? 3 : 1) {
		x0 = static_cast<int>(floorf(eye.x)) - Width / 2;
		ray0 = static_cast<int>(floorf(eye.y - eye.z)) - Height / 2 - 1;
	}

	void Shadow::Add(const Model &model, const Matrix4 &matrix) {
		const Vector3 start = matrix.GetOrigin();
		const float startU = (start.x - static_cast<float>(x0)) * Pixels,
		            startT = (start.y - start.z - static_cast<float>(ray0)) * Pixels;
		float u[3], t[3];
		for (int i = 0; i < 3; i++) {
			const Vector3 axis = matrix.GetAxis(i);
			u[i] = axis.x * Pixels;
			t[i] = (axis.y - axis.z) * Pixels;
		}
		const std::vector<Model::Part> &parts = model.GetParts();
		for (std::size_t i = 0; i < parts.size() && i < partsPerModel; i++) {
			const Vector3 &low = parts[i].low, &size = parts[i].size;
			float edgeU[3] = {u[0] * size.x, u[1] * size.y, u[2] * size.z},
			      edgeT[3] = {t[0] * size.x, t[1] * size.y, t[2] * size.z};
			Add(startU + u[0] * low.x + u[1] * low.y + u[2] * low.z,
			    startT + t[0] * low.x + t[1] * low.y + t[2] * low.z, edgeU, edgeT);
		}
	}

	void Shadow::Add(float u0, float t0, float (&u)[3], float (&t)[3]) {
		// Its outline has three edges on each side, and goes down from the topmost corner.
		// The edges that lean the most to the left come first on the left, and last on the
		// right.
		float slopes[3];
		for (int i = 0; i < 3; i++) {
			if (t[i] < 0.f) {
				u0 += u[i];
				t0 += t[i];
				u[i] = -u[i];
				t[i] = -t[i];
			}
			// those that lie flat go to the side at once
			t[i] = fmaxf(t[i], 1.e-3f);
			slopes[i] = u[i] / t[i];
		}
		int order[3] = {0, 1, 2};
		if (slopes[order[0]] > slopes[order[1]])
			std::swap(order[0], order[1]);
		if (slopes[order[1]] > slopes[order[2]])
			std::swap(order[1], order[2]);
		if (slopes[order[0]] > slopes[order[1]])
			std::swap(order[0], order[1]);

		// A row counts if its middle is inside, and so does a pixel.
		u0 += 0.5f;
		t0 -= 0.5f;
		const int first = std::max(static_cast<int>(ceilf(t0)), 0) & ~3,
		          end = std::min(static_cast<int>(ceilf(t0 + t[0] + t[1] + t[2])), +NumRows);
		if (first >= end)
			return;
		// Everything between the lines through its edges is inside: those on the left bend
		// only to the right, and those on the right only to the left. That is also true for
		// the rows above and below it, where the lines have crossed. So this can take four
		// rows at a time.
		alignas(16) Line left[3], right[3];
		for (int side = 0; side < 2; side++) {
			float us = u0, ts = t0 - static_cast<float>(first);
			for (int k = 0; k < 3; k++) {
				const int i = order[side ? 2 - k : k];
				const float slope = slopes[i], start = us - ts * slope;
				(side ? right : left)[k] = {start, slope, slope * 4.f, 0.f};
				us += u[i];
				ts += t[i];
			}
		}
		Fill(left, right, rows + first, rows + end);
	}

	void Shadow::Fill(const Line (&left)[3], const Line (&right)[3], uint64_t *row,
	                  const uint64_t *end) {
#if PS2_VU0
		static const float numbers[4] __attribute__((aligned(16))) = {0.f, 1.f, 2.f, 3.f};
		// what to add for the next rows is in vf1 to vf3 and vf4 to vf6, where the lines are
		// in vf11 to vf13 and vf14 to vf16
		asm volatile("lqc2     $vf1, 0x00(%0)\n"
		             "lqc2     $vf2, 0x10(%0)\n"
		             "lqc2     $vf3, 0x20(%0)\n"
		             "lqc2     $vf4, 0x00(%1)\n"
		             "lqc2     $vf5, 0x10(%1)\n"
		             "lqc2     $vf6, 0x20(%1)\n"
		             "lqc2     $vf8, 0(%2)\n"
		             "vsub.xyzw $vf7, $vf7, $vf7\n"
		             "vaddax.xyzw $ACC, $vf7, $vf1x\n"
		             "vmaddy.xyzw $vf11, $vf8, $vf1y\n"
		             "vaddax.xyzw $ACC, $vf7, $vf2x\n"
		             "vmaddy.xyzw $vf12, $vf8, $vf2y\n"
		             "vaddax.xyzw $ACC, $vf7, $vf3x\n"
		             "vmaddy.xyzw $vf13, $vf8, $vf3y\n"
		             "vaddax.xyzw $ACC, $vf7, $vf4x\n"
		             "vmaddy.xyzw $vf14, $vf8, $vf4y\n"
		             "vaddax.xyzw $ACC, $vf7, $vf5x\n"
		             "vmaddy.xyzw $vf15, $vf8, $vf5y\n"
		             "vaddax.xyzw $ACC, $vf7, $vf6x\n"
		             "vmaddy.xyzw $vf16, $vf8, $vf6y\n"
		             "mtc1     %3, $f0\n"
		             "cvt.s.w  $f0, $f0\n"
		             "mfc1     $8, $f0\n"
		             "qmtc2    $8, $vf9\n"
		             :
		             : "r"(left), "r"(right), "r"(numbers), "r"(Width * Pixels)
		             : "$8", "$f0", "memory");
		constexpr unsigned long long One = 1;
		for (; row < end; row += 4) {
			asm volatile("vmax.xyzw  $vf20, $vf11, $vf12\n"
			             "vmini.xyzw $vf21, $vf14, $vf15\n"
			             "vaddz.xyzw $vf11, $vf11, $vf1z\n"
			             "vaddz.xyzw $vf12, $vf12, $vf2z\n"
			             "vmax.xyzw  $vf20, $vf20, $vf13\n"
			             "vmini.xyzw $vf21, $vf21, $vf16\n"
			             "vaddz.xyzw $vf13, $vf13, $vf3z\n"
			             "vaddz.xyzw $vf14, $vf14, $vf4z\n"
			             "vmaxx.xyzw  $vf20, $vf20, $vf7x\n"
			             "vminix.xyzw $vf21, $vf21, $vf9x\n"
			             "vaddz.xyzw $vf15, $vf15, $vf5z\n"
			             "vaddz.xyzw $vf16, $vf16, $vf6z\n"
			             "vminix.xyzw $vf20, $vf20, $vf9x\n"
			             "vftoi0.xyzw $vf21, $vf21\n"
			             "vftoi0.xyzw $vf20, $vf20\n"
			             "qmfc2    $9, $vf21\n" // to
			             "qmfc2    $8, $vf20\n" // from
			             "ld       $14, 0x00(%0)\n"
			             "pmaxw    $9, $9, $8\n" // at least `from`, so that nothing is left between
			             "dsllv    $10, %1, $8\n"
			             "dsllv    $11, %1, $9\n"
			             "dsrl32   $12, $8, 0\n"
			             "dsrl32   $13, $9, 0\n"
			             "dsubu    $10, $11, $10\n"
			             "dsllv    $12, %1, $12\n"
			             "dsllv    $13, %1, $13\n"
			             "or       $14, $14, $10\n"
			             "ld       $15, 0x08(%0)\n"
			             "dsubu    $12, $13, $12\n"
			             "pcpyud   $8, $8, $8\n"
			             "pcpyud   $9, $9, $9\n"
			             "or       $15, $15, $12\n"
			             "sd       $14, 0x00(%0)\n"
			             "ld       $14, 0x10(%0)\n"
			             "dsllv    $10, %1, $8\n"
			             "dsllv    $11, %1, $9\n"
			             "dsrl32   $12, $8, 0\n"
			             "dsrl32   $13, $9, 0\n"
			             "dsubu    $10, $11, $10\n"
			             "dsllv    $12, %1, $12\n"
			             "dsllv    $13, %1, $13\n"
			             "or       $14, $14, $10\n"
			             "sd       $15, 0x08(%0)\n"
			             "dsubu    $12, $13, $12\n"
			             "ld       $15, 0x18(%0)\n"
			             "sd       $14, 0x10(%0)\n"
			             "or       $15, $15, $12\n"
			             "sd       $15, 0x18(%0)\n"
			             :
			             : "r"(row), "r"(One)
			             : "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "memory");
		}
#else
		for (float number = 0.f; row < end; row++, number += 1.f) {
			const auto at = [&](const Line &l) { return l.start + number * l.slope; };
			const float from = std::max(std::max(at(left[0]), at(left[1])), at(left[2])),
			            to = std::min(std::min(at(right[0]), at(right[1])), at(right[2]));
			constexpr float Most = +Width * +Pixels;
			const int a = static_cast<int>(std::min(std::max(from, 0.f), Most)),
			          b = static_cast<int>(std::max(std::min(to, Most), 0.f));
			if (a < b)
				*row |= (1ULL << b) - (1ULL << a);
		}
#endif
	}

	void Shadow::Draw(ModelRenderer &renderer, const Camera &cam, const Atmosphere &atmosphere) const {
		const int z0 = static_cast<int>(floorf(eye.z)) - 1, y0 = ray0 + z0;
		// tops, and sides towards the sun
		std::vector<ModelFace> &tops = ModelRenderer::scratch[0], &sides = ModelRenderer::scratch[1];
		tops.clear();
		sides.clear();
		// of the squares that have some of it, from `z0` on
		int lowest = 64, highest = 0;

		for (int k = 0; k < Height; k++) {
			uint64_t all = 0;
			for (int i = 0; i < Pixels; i++)
				all |= rows[k * Pixels + i];
			for (int j = 0; j < Width; j++) {
				constexpr uint32_t Square = (1U << Pixels) - 1U;
				if (!((all >> (j * Pixels)) & Square))
					continue;
				// The sun reaches either the top of a block, or the side of the block behind it.
				const int top = surface.GetSunEnd(x0 + j, ray0 + k),
				          side = surface.GetSunEnd(x0 + j, ray0 + k + 1);
				const bool isSide = side < top;
				const int z = isSide ? side : top;
				// A wall on the sunny side of the player is not in the shadow, but the ground at
				// the feet is. And a face can only be so far from the first one.
				const int y = ray0 + k + z;
				const bool inFront = static_cast<float>(y) + 1.44f < eye.y;
				if (z >= 64 || z < z0 || (inFront && static_cast<float>(z) < eye.z + 1.3f) ||
				    (z - z0 + Height + 1) * Pixels > 255)
					continue;

				// on top of the waves, if there are some
				constexpr int Rise = static_cast<int>(WaterWaves::Highest * Pixels + 1.f);
				const uint8_t zs = static_cast<uint8_t>((z - z0) * Pixels -
				                                        (z == 63 && atmosphere.HasWaves() ? Rise : 0)),
				              ys = static_cast<uint8_t>((y - y0) * Pixels);
				lowest = std::min(lowest, z - z0);
				highest = std::max(highest, z - z0);
				uint32_t upcoming = static_cast<uint32_t>(rows[k * Pixels] >> (j * Pixels)) & Square;
				for (int i = 0, next; i < Pixels; i = next) {
					uint32_t row = upcoming;
					for (next = i + 1; next < Pixels; next++) {
						upcoming = static_cast<uint32_t>(rows[k * Pixels + next] >> (j * Pixels)) & Square;
						if (upcoming != row)
							break;
					}
					while (row) {
						const int from = CountTrailingZeros(row), to = from + CountTrailingZeros(~(row >> from));
						row &= ~((1U << to) - 1U);
						ModelFace face = {};
						const uint8_t left = static_cast<uint8_t>(j * Pixels + from),
						              right = static_cast<uint8_t>(j * Pixels + to);
						if (isSide) {
							// for these, x and y change places, and the way along the ray is up
							face.first[0] = face.last[0] = static_cast<uint8_t>(ys + Pixels);
							face.first[1] = left;
							face.last[1] = right;
							face.first[2] = static_cast<uint8_t>(zs + Pixels - next);
							face.last[2] = static_cast<uint8_t>(zs + Pixels - i);
							sides.push_back(face);
						} else {
							face.first[0] = left;
							face.last[0] = right;
							face.first[1] = static_cast<uint8_t>(ys + i);
							face.last[1] = static_cast<uint8_t>(ys + next);
							face.first[2] = face.last[2] = zs;
							tops.push_back(face);
						}
					}
				}
			}
		}
		if (tops.empty() && sides.empty())
			return;

		ModelPlace place;
		place.origin = cam.ToView(MakeVector3(static_cast<float>(x0), static_cast<float>(y0),
		                                      static_cast<float>(z0)));
		for (int i = 0; i < 3; i++)
			place.axes[i] = cam.Turn(MakeVector3(i == 0, i == 1, i == 2) * (1.f / Pixels));
		// a hair closer than the block that it is on
		place.depth = WorldDepth * 1.004f;

		const float low[3] = {0.f, static_cast<float>(lowest * Pixels),
		                      static_cast<float>((lowest - 1) * Pixels)},
		            high[3] = {static_cast<float>(+Width * +Pixels),
		                       static_cast<float>((Height + highest) * Pixels),
		                       static_cast<float>((highest + 1) * Pixels)};
		const ModelRenderer::Seen seen = renderer.CheckBox(place, low, high);
		if (seen == ModelRenderer::Seen::Nothing)
			return;

		ModelBatch batch = {};
		const Vector3 shade = surface.GetShade();
		batch.alpha = static_cast<uint8_t>((1.f - (shade.x + shade.y + shade.z) * (1.f / 3.f)) *
		                                   atmosphere.GetFog(distance).g * 128.f);
		const auto add = [&](const std::vector<ModelFace> &faces, uint8_t axis) {
			batch.axis = axis;
			// mostly there is no need to look at every face
			if (seen == ModelRenderer::Seen::All)
				renderer.AddBrief(faces, place, batch);
			else
				renderer.AddFaces(faces.data(), static_cast<int>(faces.size()), place, batch);
		};
		add(tops, 2);
		add(sides, 1);
	}
} // namespace ps2
