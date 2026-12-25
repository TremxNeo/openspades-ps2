// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "clouds.h"

#include <algorithm>
#include <cmath>

using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;

namespace ps2 {
	namespace {
		/** Where they begin to fade, and where they are gone. */
		constexpr float FadeStart = 120.f, FadeEnd = 390.f;

		/** Always the same number from 0 to 1 for a place. */
		float Random(int x, int y) {
			uint32_t v = static_cast<uint32_t>(x) * 374761393U + static_cast<uint32_t>(y) * 668265263U;
			v = (v ^ (v >> 13)) * 1274126177U;
			return static_cast<float>((v ^ (v >> 16)) & 0xffffU) * (1.f / 65535.f);
		}
		/** Hills with a distance of `step` that repeat themselves after `size`. */
		float Noise(int x, int y, int step, int size) {
			const int x0 = x / step, y0 = y / step, n = size / step;
			const auto smooth = [](float t) { return t * t * (3.f - 2.f * t); };
			const float u = smooth(static_cast<float>(x % step) / step),
			            v = smooth(static_cast<float>(y % step) / step);
			const auto at = [&](int i, int j) { return Random((x0 + i) % n + step * 101, (y0 + j) % n); };
			const float top = at(0, 0) + (at(1, 0) - at(0, 0)) * u,
			            low = at(0, 1) + (at(1, 1) - at(0, 1)) * u;
			return top + (low - top) * v;
		}
	} // namespace

	Clouds::Clouds() {
		for (int y = 0; y < PatternSize; y++)
			for (int x = 0; x < PatternSize; x++) {
				const float v = Noise(x, y, 8, PatternSize) * .5f + Noise(x, y, 4, PatternSize) * .35f +
				                Noise(x, y, 1, PatternSize) * .15f;
				pattern[y * PatternSize + x] = v > .62f ? 2 : v > .53f ? 1 : 0;
			}
	}

	int Clouds::CountFaces() const {
		return current < 0 ? 0 : static_cast<int>(shapes[current].fours.size()) * 4;
	}

	bool Clouds::HidesSun(Vector3 eye) const {
		// its rays go one block down for each block towards +y
		const float up = eye.z - (TopZ + BlockHeight * 2.f);
		return up > 0.f && At(static_cast<int>(floorf((eye.x - drift) / BlockSize)),
		                      static_cast<int>(floorf((eye.y - up) / BlockSize))) != 0;
	}

	void Clouds::Make(Shape &shape) const {
		/** Where a cloud starts and ends, by its thickness, in blocks from `TopZ`. */
		constexpr uint8_t Tops[3] = {0, 1, 0}, Bottoms[3] = {0, 3, 4};
		const float sky[3] = {static_cast<float>(shape.skyColor.x), static_cast<float>(shape.skyColor.y),
		                      static_cast<float>(shape.skyColor.z)};
		// white in daylight, and hardly there at night
		const float day = std::max(std::max(sky[0], sky[1]), sky[2]) * .68f;

		shape.fours.clear();
		std::vector<ModelFace> &sides = ModelRenderer::scratch[0];
		const auto finish = [&] {
			for (std::size_t i = 0; i < sides.size(); i += 4) {
				Four four;
				for (std::size_t k = 0; k < 4; k++)
					four.faces[k] = sides[std::min(i + k, sides.size() - 1)];
				shape.fours.push_back(four);
			}
			sides.clear();
		};
		sides.clear();
		for (int patch = 0; patch < NumPatches * NumPatches; patch++) {
			const int px = patch % NumPatches * PatchSize, py = patch / NumPatches * PatchSize;
			for (int axis = 0; axis < 3; axis++) {
				shape.first[patch][axis] = static_cast<int>(shape.fours.size());
				for (int y = py; y < py + PatchSize; y++)
					for (int x = px; x < px + PatchSize; x++) {
						const int cx = shape.x + x - Reach, cy = shape.y + y - Reach, thick = At(cx, cy);
						if (!thick)
							continue;
						const float dx = (x - Reach) * BlockSize, dy = (y - Reach) * BlockSize;
						const float fade = std::min((FadeEnd - sqrtf(dx * dx + dy * dy)) *
						                              (1.f / (FadeEnd - FadeStart)),
						                            1.f);
						if (fade <= .02f)
							continue;
						// the side towards the eye, if nothing is in front of it
						int next = 0;
						float light = thick == 2 ? .78f : .86f;
						bool far = false;
						if (axis == 0) {
							far = x < Reach;
							next = x == Reach ? 2 : At(cx + (far ? 1 : -1), cy);
							light = .93f;
						} else if (axis == 1) {
							far = y < Reach;
							next = y == Reach ? 2 : At(cx, cy + (far ? 1 : -1));
							light = far ? .88f : 1.f; // the sun is in the north
						}
						if (axis < 2 && next >= thick)
							continue;

						ModelFace face = {};
						const uint8_t bottom = Bottoms[thick];
						const uint8_t top = axis == 2 ? bottom : next ? Bottoms[next] : Tops[thick];
						// see `ModelFace` for the order
						const int along = axis == 1 ? y : x, across = axis == 1 ? x : y;
						face.first[0] = static_cast<uint8_t>(axis == 2 ? along : along + far);
						face.last[0] = static_cast<uint8_t>(axis == 2 ? along + 1 : along + far);
						face.first[1] = static_cast<uint8_t>(across);
						face.last[1] = static_cast<uint8_t>(across + 1);
						face.first[2] = top;
						face.last[2] = bottom;
						uint8_t *const color = &face.r;
						for (int i = 0; i < 3; i++) {
							const float lit = std::min((sky[i] * .34f + day) * light, 255.f);
							color[i] = static_cast<uint8_t>(sky[i] + (lit - sky[i]) * fade);
						}
						sides.push_back(face);
					}
				finish();
			}
			shape.first[patch][3] = static_cast<int>(shape.fours.size());
		}
	}

	void Clouds::Draw(ModelRenderer &renderer, const Camera &cam, IntVector3 skyColor) {
		drift = fmodf(drift, PatternSize * BlockSize);
		const int x = static_cast<int>(floorf((cam.x - drift) / BlockSize)),
		          y = static_cast<int>(floorf(cam.y / BlockSize));
		age++;
		constexpr int PicturesInUse = 3;
		if (current < 0 || (age > PicturesInUse && (shapes[current].x != x || shapes[current].y != y ||
		                                            !(shapes[current].skyColor == skyColor)))) {
			current = current == 0 ? 1 : 0;
			shapes[current].x = x;
			shapes[current].y = y;
			shapes[current].skyColor = skyColor;
			Make(shapes[current]);
			age = 0;
		}
		const Shape &shape = shapes[current];

		ModelPlace place;
		place.origin = cam.ToView(MakeVector3((shape.x - Reach) * BlockSize + drift,
		                                      (shape.y - Reach) * BlockSize, TopZ));
		place.axes[0] = cam.Turn(MakeVector3(BlockSize, 0, 0));
		place.axes[1] = cam.Turn(MakeVector3(0, BlockSize, 0));
		place.axes[2] = cam.Turn(MakeVector3(0, 0, BlockHeight));
		place.depth = WorldDepth;
		ModelBatch batch = {};
		batch.alpha = 0x80;
		batch.spread = .002f;
		for (float &light : batch.light)
			light = 1.f;

		for (int patch = 0; patch < NumPatches * NumPatches; patch++) {
			const int *const first = shape.first[patch];
			if (first[0] == first[3])
				continue;
			const float low[3] = {static_cast<float>(patch % NumPatches * PatchSize),
			                      static_cast<float>(patch / NumPatches * PatchSize), 0.f};
			const float high[3] = {low[0] + PatchSize, low[1] + PatchSize, 4.f};
			const ModelRenderer::Seen seen = renderer.CheckBox(place, low, high);
			if (seen == ModelRenderer::Seen::Nothing)
				continue;
			for (int axis = 0; axis < 3; axis++) {
				const int count = (first[axis + 1] - first[axis]) * 4;
				if (!count)
					continue;
				batch.axis = static_cast<uint8_t>(axis);
				const ModelFace *const faces = shape.fours[first[axis]].faces;
				if (seen == ModelRenderer::Seen::All)
					renderer.AddSimple(faces, count, place, batch);
				else
					renderer.AddFaces(faces, count, place, batch);
			}
		}
	}
} // namespace ps2
