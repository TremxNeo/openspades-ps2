// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "shadow.h"

#include <algorithm>
#include <cmath>

#include "bits.h"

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
		const int first = std::max(static_cast<int>(ceilf(t0)), 0),
		          end = std::min(static_cast<int>(ceilf(t0 + t[0] + t[1] + t[2])), +NumRows);
		if (first >= end)
			return;
		int left[NumRows];
		for (int side = 0; side < 2; side++) {
			float us = u0, ts = t0;
			int row = first;
			for (int k = 0; k < 3 && row < end; k++) {
				const int i = order[side ? 2 - k : k];
				const float next = ts + t[i], slope = slopes[i];
				float at = us + (static_cast<float>(row) - ts) * slope;
				for (; row < end && static_cast<float>(row) < next; row++, at += slope) {
					const int pixel = std::max(static_cast<int>(at), 0);
					if (!side) {
						left[row] = pixel;
					} else if (left[row] < pixel) {
						const int right = std::min(pixel, Width * Pixels), from = left[row];
						if (from < right)
							rows[row] |= (~0ULL >> (64 - (right - from))) << from;
					}
				}
				us += u[i];
				ts = next;
			}
			// what is rounded away at the end
			for (; !side && row < end; row++)
				left[row] = Width * Pixels;
		}
	}

	void Shadow::Draw(ModelRenderer &renderer, const Camera &cam, const Atmosphere &atmosphere) const {
		const int z0 = static_cast<int>(floorf(eye.z)) - 1, y0 = ray0 + z0;
		// tops, and sides towards the sun
		std::vector<ModelFace> &tops = ModelRenderer::scratch[0], &sides = ModelRenderer::scratch[1];
		tops.clear();
		sides.clear();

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

				const uint8_t zs = static_cast<uint8_t>((z - z0) * Pixels),
				              ys = static_cast<uint8_t>((y - y0) * Pixels);
				for (int i = 0, next; i < Pixels; i = next) {
					uint32_t row = static_cast<uint32_t>(rows[k * Pixels + i] >> (j * Pixels)) & Square;
					next = i + 1;
					while (next < Pixels &&
					       (static_cast<uint32_t>(rows[k * Pixels + next] >> (j * Pixels)) & Square) == row)
						next++;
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

		ModelBatch batch = {};
		const Vector3 shade = surface.GetShade();
		batch.alpha = static_cast<uint8_t>((1.f - (shade.x + shade.y + shade.z) * (1.f / 3.f)) *
		                                   atmosphere.GetFog(distance).g * 128.f);
		batch.axis = 2;
		renderer.AddFaces(tops.data(), static_cast<int>(tops.size()), place, batch);
		batch.axis = 1;
		renderer.AddFaces(sides.data(), static_cast<int>(sides.size()), place, batch);
	}
} // namespace ps2
