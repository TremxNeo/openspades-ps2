// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include <Core/MemoryStream.h>

#include "clip.h"
#include "surface_map.h"
#include "vu0.h"

using spades::Handle;
using spades::MakeVector3;
using spades::Matrix4;
using spades::Vector3;
using spades::VoxelModel;

namespace ps2 {
	namespace {
		constexpr float NearClip = 0.05f;
	}

	std::vector<SolidVertex> ModelRenderer::triangles;
	Pile<ModelBatch> ModelRenderer::batches;
	Pile<ModelPlace> ModelRenderer::places;
	std::vector<ModelFace> ModelRenderer::scratch[2];
	Model::Four ModelRenderer::brief[MaxBrief];
	int ModelRenderer::numBrief = 0;
	std::vector<ModelRenderer::Lamp> ModelRenderer::lamps;

	namespace {
		Handle<VoxelModel> LoadModel(Assets::Blob kv6) {
			spades::MemoryStream stream(reinterpret_cast<const char *>(kv6.data), kv6.size);
			return VoxelModel::LoadKV6(stream);
		}
	} // namespace

	Model::Model(Assets::Blob kv6) {
		const Handle<VoxelModel> voxels = LoadModel(kv6);
		*this = Model(*voxels);
		FindParts(*voxels);
	}

	void Model::FindParts(const VoxelModel &voxels) {
		const int size[3] = {voxels.GetWidth(), voxels.GetHeight(), voxels.GetDepth()};
		std::vector<bool> known(size[0] * size[1] * size[2]);
		const auto isKnown = [&](int x, int y, int z) {
			return known[(z * size[1] + y) * size[0] + x];
		};
		// the largest box that fits, then the one that adds the most to that, and so on
		constexpr std::size_t MaxParts = 12;
		int all = 0;
		while (parts.size() < MaxParts) {
			int most = 0, bestLow[3], bestHigh[3];
			for (int x = 0; x < size[0]; x++)
				for (int y = 0; y < size[1]; y++)
					for (int z = 0; z < size[2]; z++) {
						// it starts at an edge
						if (!voxels.IsSolid(x, y, z) || isKnown(x, y, z) ||
						    voxels.IsSolid(x - 1, y, z) + voxels.IsSolid(x, y - 1, z) +
						        voxels.IsSolid(x, y, z - 1) > 1)
							continue;
						for (int order = 0; order < 3; order++) {
							const int start[3] = {x, y, z};
							int end[3] = {x + 1, y + 1, z + 1};
							for (int i = 0; i < 3; i++) {
								const int axis = (order + i) % 3;
								const auto grows = [&] {
									if (end[axis] >= size[axis])
										return false;
									int from[3] = {x, y, z}, to[3] = {end[0], end[1], end[2]};
									from[axis] = end[axis];
									to[axis] = end[axis] + 1;
									for (int a = from[0]; a < to[0]; a++)
										for (int b = from[1]; b < to[1]; b++)
											for (int c = from[2]; c < to[2]; c++)
												if (!voxels.IsSolid(a, b, c))
													return false;
									return true;
								};
								while (grows())
									end[axis]++;
							}
							if ((end[0] - x) * (end[1] - y) * (end[2] - z) <= most)
								continue;
							int sum = 0;
							for (int a = x; a < end[0]; a++)
								for (int b = y; b < end[1]; b++)
									for (int c = z; c < end[2]; c++)
										sum += !isKnown(a, b, c);
							if (sum <= most)
								continue;
							most = sum;
							std::copy(start, start + 3, bestLow);
							std::copy(end, end + 3, bestHigh);
						}
					}
			all += most;
			// nobody misses the rest
			if (!most || most * 40 < all)
				break;
			for (int a = bestLow[0]; a < bestHigh[0]; a++)
				for (int b = bestLow[1]; b < bestHigh[1]; b++)
					for (int c = bestLow[2]; c < bestHigh[2]; c++)
						known[(c * size[1] + b) * size[0] + a] = true;
			parts.push_back({origin + MakeVector3(bestLow[0], bestLow[1], bestLow[2]),
			                 MakeVector3(bestHigh[0] - bestLow[0], bestHigh[1] - bestLow[1],
			                             bestHigh[2] - bestLow[2])});
		}
	}

	Model::Model(const VoxelModel &voxels) {
		const VoxelModel *model = &voxels;
		// (0, 0, 0) is the centre of voxel (0, 0, 0), as in GLVoxelModel
		origin = model->GetOrigin() - 0.5f;

		const int size[3] = {model->GetWidth(), model->GetHeight(), model->GetDepth()};
		constexpr uint32_t Open = 0xff000000U; // no face here

		std::vector<ModelFace> faces;
		std::vector<uint32_t> layer;
		faces.reserve(64);
		layer.reserve(std::max(std::max(size[0] * size[1], size[1] * size[2]), size[2] * size[0]));
		for (int direction = 0; direction < 6; direction++) {
			faces.clear();
			const int axis = direction >> 1, step = (direction & 1) ? 1 : -1;
			const int uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
			const int us = size[uAxis], vs = size[vAxis];
			layer.resize(us * vs);

			for (int a = 0; a < size[axis]; a++) {
				for (int v = 0; v < vs; v++)
					for (int u = 0; u < us; u++) {
						int p[3];
						p[axis] = a;
						p[uAxis] = u;
						p[vAxis] = v;
						uint32_t &cell = layer[v * us + u];
						cell = Open;
						if (!model->IsSolid(p[0], p[1], p[2]))
							continue;
						const uint32_t color = model->GetColor(p[0], p[1], p[2]) & 0xffffff;
						p[axis] += step;
						if (!model->IsSolid(p[0], p[1], p[2]))
							cell = color;
					}

				// grow each face as wide and then as high as its colour goes
				for (int v = 0; v < vs; v++)
					for (int u = 0; u < us; u++) {
						const uint32_t color = layer[v * us + u];
						if (color == Open)
							continue;
						int w = 1, h = 1;
						while (u + w < us && layer[v * us + u + w] == color)
							w++;
						for (bool same = true; same && v + h < vs;) {
							for (int i = 0; i < w; i++)
								if (layer[(v + h) * us + u + i] != color)
									same = false;
							if (same)
								h++;
						}
						for (int j = 0; j < h; j++)
							for (int i = 0; i < w; i++)
								layer[(v + j) * us + u + i] = Open;

						int from[3], to[3];
						from[axis] = to[axis] = a + (step > 0 ? 1 : 0);
						from[uAxis] = u;
						to[uAxis] = u + w;
						from[vAxis] = v;
						to[vAxis] = v + h;
						ModelFace face = {};
						for (int i = 0; i < 3; i++) {
							face.first[i] = static_cast<uint8_t>(from[Axis(axis, i)]);
							face.last[i] = static_cast<uint8_t>(to[Axis(axis, i)]);
						}
						face.r = static_cast<uint8_t>(color);
						face.g = static_cast<uint8_t>(color >> 8);
						face.b = static_cast<uint8_t>(color >> 16);
						face.custom = color == 0;
						faces.push_back(face);
					}
			}
			AddDirection(direction, faces);
		}
		fours.shrink_to_fit();
		Finish();
	}

	void Model::AddDirection(int direction, const std::vector<ModelFace> &faces) {
		const int axis = direction >> 1;
		first[direction] = static_cast<int>(fours.size());
		for (std::size_t i = 0; i < faces.size(); i += 4) {
			Four four;
			for (std::size_t k = 0; k < 4; k++)
				four.faces[k] = faces[std::min(i + k, faces.size() - 1)];
			fours.push_back(four);
		}
		first[direction + 1] = static_cast<int>(fours.size());
		for (const ModelFace &face : faces) {
			const uint8_t color[3] = {face.r, face.g, face.b};
			for (int i = 0; i < 3; i++) {
				brightest[i] = std::max(brightest[i], color[i]);
				uint8_t &l = low[Axis(axis, i)], &h = high[Axis(axis, i)];
				l = std::min(l, face.first[i]);
				h = std::max(h, face.last[i]);
			}
		}
	}

	void Model::Finish() {
		const float from[3] = {origin.x, origin.y, origin.z};
		for (int i = 0; i < 3; i++) {
			const float l = low[i], h = high[i];
			shape.first[i] = from[i];
			shape.middle[i] = from[i] + (l + h) * .5f;
			shape.half[i] = (h - l) * .5f;
			shape.perBrightest[i] = 1.f / static_cast<float>(brightest[i]);
		}
		shape.first[3] = shape.middle[3] = shape.half[3] = shape.perBrightest[3] = 0.f;
	}

	Model Model::GetBox() const {
		Model box;
		box.origin = origin;
		box.parts = parts;
		for (int direction = 0; direction < 6; direction++) {
			const int axis = direction >> 1;
			ModelFace side = {};

			// the colour with the largest area
			std::map<uint32_t, int> areas;
			int largest = 0;
			for (int i = first[direction] * 4; i < first[direction + 1] * 4; i++) {
				const ModelFace &face = fours[i / 4].faces[i % 4];
				int area = 1;
				for (int k = 0; k < 3; k++)
					if (face.last[k] != face.first[k])
						area *= face.last[k] - face.first[k];
				int &sum = areas[face.r | (face.g << 8) | (face.b << 16) | (face.custom << 24)];
				sum += area;
				if (sum > largest) {
					largest = sum;
					side = face;
				}
			}
			for (int i = 0; i < 3; i++) {
				side.first[i] = low[Axis(axis, i)];
				side.last[i] = high[Axis(axis, i)];
			}
			const int across = Across(axis);
			if (direction & 1)
				side.first[across] = side.last[across];
			else
				side.last[across] = side.first[across];
			box.AddDirection(direction, {side});
		}
		box.Finish();
		return box;
	}

	ModelRenderer::ModelRenderer(const Camera &cam, const Atmosphere &atmosphere, bool canHideLight)
	    : scaleX(ViewW * 0.5f / cam.tanX), scaleY(ViewH * 0.5f / cam.tanY), cam(cam),
	      atmosphere(atmosphere), canHideLight(canHideLight), view() {
		for (int i = 0; i < 3; i++) {
			const Vector3 axis = cam.Turn(MakeVector3(i == 0, i == 1, i == 2));
			view.axes[i][0] = axis.x;
			view.axes[i][1] = axis.y;
			view.axes[i][2] = axis.z;
		}
		view.eye[0] = cam.x;
		view.eye[1] = cam.y;
		view.eye[2] = cam.z;
		view.picture[0] = cam.tanX;
		view.picture[1] = cam.tanY;
		view.guard[0] = cam.tanX * (GuardBand / (ViewW * 0.5f));
		view.guard[1] = cam.tanY * (GuardBand / MostLines / (ViewH * 0.5f));
		view.picture[2] = view.guard[2] = 1.f;
		view.nearest[2] = NearClip;
		view.fogColor[0] = static_cast<float>(atmosphere.fogColor.x);
		view.fogColor[1] = static_cast<float>(atmosphere.fogColor.y);
		view.fogColor[2] = static_cast<float>(atmosphere.fogColor.z);
		view.stepsPerBlock = atmosphere.GetStepsPerBlock();
		view.mostSteps = static_cast<float>(+Atmosphere::Steps);
		SetDepth(WorldDepth);
		SetLight(MakeVector3(1.f, 1.f, 1.f));
		SetCustom(MakeVector3(0.f, 0.f, 0.f));
		Clear();
	}

	void ModelRenderer::SetDepth(float d) {
		depthScale = d;
		// more than the largest depth does not fit into the GS's numbers
		view.nearestForGuard[2] = std::max(+NearClip, depthScale);
	}

	void ModelRenderer::SetCustom(Vector3 color) {
		customColor = color;
		const float from[3] = {color.x, color.y, color.z};
		for (int i = 0; i < 3; i++) {
			view.custom[i] = from[i] * 255.f;
			view.perCustom[i] = 1.f / std::max(view.custom[i], 1.f);
		}
	}

	void ModelRenderer::SetLamps(Vector3 light) {
		// most of what there is has none
		if (light.x + light.y + light.z < .02f) {
			light = MakeVector3(0.f, 0.f, 0.f);
			if (lamps.empty())
				return;
		}
		if (!lamps.empty() && lamps.back().light.x == light.x && lamps.back().light.y == light.y &&
		    lamps.back().light.z == light.z)
			return;
		lamps.push_back({light, batches.GetCount(), static_cast<int>(triangles.size())});
	}

	void ModelRenderer::KeepLit() {
		int numBatches = 0, numTriangles = 0;
		for (std::size_t i = 0; i < lamps.size(); i++) {
			const Lamp &lamp = lamps[i];
			const float light[3] = {lamp.light.x, lamp.light.y, lamp.light.z};
			if (light[0] + light[1] + light[2] <= 0.f)
				continue;
			const bool last = i + 1 == lamps.size();
			const int endBatch = last ? batches.GetCount() : lamps[i + 1].batches;
			for (int j = lamp.batches; j < endBatch; j++) {
				ModelBatch &batch = batches.Get()[numBatches++];
				batch = batches.Get()[j];
				for (int k = 0; k < 3; k++) {
					batch.light[k] *= light[k];
					batch.custom[k] *= light[k];
					batch.fog[k] = 0.f;
				}
				// as much of it as the GS can add
				batch.alpha = 127.f;
			}
			const int endTriangle = last ? static_cast<int>(triangles.size()) : lamps[i + 1].triangles;
			for (int j = lamp.triangles; j < endTriangle; j++) {
				SolidVertex &v = triangles[numTriangles++];
				v = triangles[j];
				uint32_t color = 0x80000000U;
				for (int k = 0; k < 3; k++)
					color |= static_cast<uint32_t>(static_cast<float>(v.color >> (k * 8) & 255U) * light[k])
					         << (k * 8);
				v.color = color;
				v.depth = std::min(v.depth * Closer, 1.f);
			}
		}
		// Those are the same places again, and the depth is not exact.
		for (int i = 0; i < places.GetCount(); i++) {
			ModelPlace &place = places.Get()[i];
			if (place.origin.z > 4.f)
				place.depth *= Closer;
		}
		batches.Clear();
		batches.Add(numBatches);
		triangles.resize(numTriangles);
		lamps.clear();
	}

	Vector3 ModelRenderer::GetLamps(const SurfaceMap &surface, Vector3 place) const {
		if (!surface.IsNight() ||
		    (!canHideLight && !surface.IsVisible(MakeVector3(cam.x, cam.y, cam.z), place)))
			return MakeVector3(0.f, 0.f, 0.f);
		return surface.LampsAt(place);
	}

	void ModelRenderer::LightLike(const SurfaceMap &surface, Vector3 place) {
		SetLight(surface.LightAt(place));
		SetLamps(GetLamps(surface, place));
	}

	void ModelRenderer::Flatten(spades::IntVector3 color) {
		for (; flatBatches < batches.GetCount(); flatBatches++) {
			ModelBatch &batch = batches.Get()[flatBatches];
			const int parts[3] = {color.x, color.y, color.z};
			for (int i = 0; i < 3; i++) {
				batch.light[i] = batch.custom[i] = 0.f;
				batch.fog[i] = static_cast<float>(parts[i]);
			}
		}
		for (; flatTriangles < static_cast<int>(triangles.size()); flatTriangles++)
			triangles[flatTriangles].color = RGBA(color.x, color.y, color.z);
	}

	void ModelRenderer::Add(const Model &model, const Matrix4 &matrix, Vector3 color) {
		if (color.x != customColor.x || color.y != customColor.y || color.z != customColor.z)
			SetCustom(color);
		ModelPlace &place = *places.Reserve(1);
		// A face is seen from its front if the eye is on that side of its plane. For each axis,
		// this is the voxel that the eye is in.
		int eyes[4] __attribute__((aligned(16)));
		/** Added to them, so that they can be rounded down in the quick way. */
		constexpr int Bias = 8192;
		// brightness as in SWModelRenderer: light from above and one side
		constexpr float Middle = 192.f / 256.f, Sides = 62.f / 256.f, Sun = -0.707f;
		bool simple;

#if PS2_VU0
		static const float numbers[2][4] __attribute__((aligned(16))) = {
		  {Middle, Sides * Sun, 0.f, 0x80}, {Bias, Bias, Bias, 255.f}};
		// The axes and the origin in camera space (vf12 to vf15), where the first voxel is
		// (vf16), the middle of the box around it (vf17), and how far that goes from there along
		// each axis of the camera (vf18).
		uint64_t outside;
		int step;
		asm volatile("lqc2     $vf1, 0x00(%[matrix])\n"
		             "lqc2     $vf4, 0x30(%[matrix])\n"
		             "lqc2     $vf8, 0x30(%[view])\n"
		             "lqc2     $vf2, 0x10(%[matrix])\n"
		             "lqc2     $vf5, 0x00(%[view])\n"
		             "vsub.xyz $vf4, $vf4, $vf8\n"
		             "lqc2     $vf3, 0x20(%[matrix])\n"
		             "lqc2     $vf6, 0x10(%[view])\n"
		             "lqc2     $vf7, 0x20(%[view])\n"
		             "vmul.xy  $vf26, $vf4, $vf4\n"
		             "vmulax.xyzw  $ACC, $vf5, $vf1x\n"
		             "vmadday.xyzw $ACC, $vf6, $vf1y\n"
		             "vmaddz.xyzw  $vf12, $vf7, $vf1z\n"
		             "vaddy.x  $vf26, $vf26, $vf26y\n" // the distance along the ground, for the fog
		             "vmulax.xyzw  $ACC, $vf5, $vf2x\n"
		             "vmadday.xyzw $ACC, $vf6, $vf2y\n"
		             "vmaddz.xyzw  $vf13, $vf7, $vf2z\n"
		             "vsqrt    $Q, $vf26x\n"
		             "vmulax.xyzw  $ACC, $vf5, $vf3x\n"
		             "vmadday.xyzw $ACC, $vf6, $vf3y\n"
		             "vmaddz.xyzw  $vf14, $vf7, $vf3z\n"
		             "vmulax.xyzw  $ACC, $vf5, $vf4x\n"
		             "vmadday.xyzw $ACC, $vf6, $vf4y\n"
		             "vmaddz.xyzw  $vf15, $vf7, $vf4z\n"
		             "lqc2     $vf9, 0x00(%[shape])\n"
		             "lqc2     $vf10, 0x10(%[shape])\n"
		             "lqc2     $vf11, 0x20(%[shape])\n"
		             "sqc2     $vf12, 0x00(%[place])\n"
		             "vmulaw.xyz  $ACC, $vf15, $vf0w\n"
		             "vmaddax.xyz $ACC, $vf12, $vf9x\n"
		             "vmadday.xyz $ACC, $vf13, $vf9y\n"
		             "vmaddz.xyz  $vf16, $vf14, $vf9z\n"
		             "sqc2     $vf13, 0x10(%[place])\n"
		             "vmulaw.xyz  $ACC, $vf15, $vf0w\n"
		             "vmaddax.xyz $ACC, $vf12, $vf10x\n"
		             "vmadday.xyz $ACC, $vf13, $vf10y\n"
		             "vmaddz.xyz  $vf17, $vf14, $vf10z\n"
		             "sqc2     $vf14, 0x20(%[place])\n"
		             "vmulx.xyz   $vf18, $vf12, $vf11x\n"
		             "vmuly.xyz   $vf19, $vf13, $vf11y\n"
		             "vmulz.xyz   $vf20, $vf14, $vf11z\n"
		             "vabs.xyz    $vf21, $vf17\n"
		             "vabs.xyz    $vf18, $vf18\n"
		             "vabs.xyz    $vf19, $vf19\n"
		             "vabs.xyz    $vf20, $vf20\n"
		             "sqc2     $vf16, 0x30(%[place])\n"
		             "lqc2     $vf22, 0x40(%[view])\n"
		             "vadd.xyz    $vf18, $vf18, $vf19\n"
		             "lqc2     $vf23, 0x50(%[view])\n"
		             "lqc2     $vf24, 0x60(%[view])\n"
		             "lqc2     $vf25, 0x70(%[view])\n"
		             "vadd.xyz    $vf18, $vf18, $vf20\n"
		             "lqc2     $vf27, 0x90(%[view])\n"
		             "vwaitq\n"
		             "vaddq.x     $vf26, $vf0, $Q\n"
		             // Less than 0 if all of it is past an edge of the picture, or behind the eye.
		             "vsub.xy     $vf24, $vf21, $vf18\n"
		             "vadd.xy     $vf25, $vf21, $vf18\n"
		             "vmulaz.xyz  $ACC, $vf22, $vf17z\n"
		             "vmulx.x     $vf26, $vf26, $vf27x\n"
		             "vmaddaz.xyz $ACC, $vf22, $vf18z\n"
		             "vmsubw.xyz  $vf24, $vf24, $vf0w\n"
		             // And if any of it is past what the GS can address.
		             "vmulaz.xyz  $ACC, $vf23, $vf17z\n"
		             "vminiy.x    $vf26, $vf26, $vf27y\n"
		             "vmsubaz.xyz $ACC, $vf23, $vf18z\n"
		             "vmsubw.xyz  $vf25, $vf25, $vf0w\n"
		             "qmfc2    $8, $vf24\n"
		             "vftoi0.x    $vf26, $vf26\n"
		             "qmfc2    $9, $vf25\n"
		             "pcgtw    $8, $0, $8\n"
		             "pcgtw    $9, $0, $9\n"
		             "ppach    $8, $9, $8\n"
		             "qmfc2    %[step], $vf26\n"
		             "ppacb    %[outside], $0, $8\n"
		             "sll      %[step], %[step], 0\n"
		             : [outside] "=&r"(outside), [step] "=&r"(step)
		             : [matrix] "r"(matrix.m), [view] "r"(&view), [shape] "r"(&model.shape),
		               [place] "r"(&place)
		             : "$8", "$9", "memory");
		place.depth = depthScale;
		if (static_cast<uint32_t>(outside))
			return;
		simple = !(outside >> 32);

		// Then the light times what the fog leaves of it (vf20), the most that fits (vf21), the
		// fog (vf22), the custom colour (vf23), and for each axis how bright both sides are
		// (vf24 and vf25).
		asm volatile("vmul.xyz    $vf5, $vf1, $vf1\n"
		             "vmul.xyz    $vf6, $vf1, $vf4\n"
		             "vmul.xyz    $vf7, $vf2, $vf4\n"
		             "vmul.xyz    $vf8, $vf3, $vf4\n"
		             "vaddy.x     $vf5, $vf5, $vf5y\n"
		             "vaddy.x     $vf10, $vf6, $vf6y\n"
		             "vaddx.y     $vf10, $vf7, $vf7x\n"
		             "vaddx.z     $vf10, $vf8, $vf8x\n"
		             "vaddz.x     $vf5, $vf5, $vf5z\n"
		             "vaddz.x     $vf10, $vf10, $vf6z\n"
		             "vaddz.y     $vf10, $vf10, $vf7z\n"
		             "vaddy.z     $vf10, $vf10, $vf8y\n"
		             "vrsqrt      $Q, $vf0w, $vf5x\n"
		             "vaddy.x     $vf11, $vf0, $vf1y\n"
		             "vaddz.y     $vf11, $vf2, $vf2z\n"
		             "vaddy.z     $vf11, $vf3, $vf3y\n"
		             "lqc2     $vf5, 0(%[seen])\n"
		             "lqc2     $vf26, 0x80(%[view])\n"
		             "lqc2     $vf20, 0xa0(%[view])\n"
		             "vaddz.x     $vf11, $vf11, $vf1z\n"
		             "lqc2     $vf23, 0xb0(%[view])\n"
		             "lqc2     $vf21, 0xc0(%[view])\n"
		             "lqc2     $vf6, 0x30(%[shape])\n"
		             "lqc2     $vf7, 0x00(%[numbers])\n"
		             "lqc2     $vf8, 0x10(%[numbers])\n"
		             "vmul.xyzw   $vf20, $vf20, $vf5\n"
		             "vmulaw.xyz  $ACC, $vf26, $vf0w\n"
		             "vmsub.xyz   $vf22, $vf26, $vf5\n"
		             "vmini.xyzw  $vf21, $vf21, $vf6\n"
		             "vmove.w     $vf22, $vf7\n" // alpha
		             "vwaitq\n"
		             "vmulq.xyz   $vf10, $vf10, $Q\n"
		             "vmulq.xyz   $vf11, $vf11, $Q\n"
		             "vsubw.xyz   $vf6, $vf22, $vf8w\n" // the fog - 255
		             "vsub.xyz    $vf9, $vf8, $vf9\n"
		             "vmulq.xyz   $vf10, $vf10, $Q\n"
		             "vaddax.xyz  $ACC, $vf0, $vf7x\n"
		             "vmsuby.xyz  $vf24, $vf11, $vf7y\n"
		             "vmaddy.xyz  $vf25, $vf11, $vf7y\n"
		             "vsub.xyz    $vf9, $vf9, $vf10\n"
		             "vmul.xyz    $vf21, $vf21, $vf6\n"
		             "vftoi0.xyz  $vf9, $vf9\n"
		             "vsub.xyz    $vf21, $vf0, $vf21\n"
		             "sqc2     $vf9, 0(%[eyes])\n"
		             :
		             : [seen] "r"(atmosphere.GetFogTable() + step), [view] "r"(&view),
		               [shape] "r"(&model.shape), [numbers] "r"(numbers), [eyes] "r"(eyes)
		             : "memory");
		const auto shade = [](ModelBatch *batch, int side) {
			if (side)
				asm volatile("vmulx.xyzw  $vf10, $vf20, $vf25x\n" : :);
			else
				asm volatile("vmulx.xyzw  $vf10, $vf20, $vf24x\n" : :);
			asm volatile("sqc2     $vf22, 0x20(%0)\n"
			             "vmini.xyzw  $vf10, $vf10, $vf21\n"
			             "vmul.xyzw   $vf11, $vf10, $vf23\n"
			             "sqc2     $vf10, 0x00(%0)\n"
			             "sqc2     $vf11, 0x10(%0)\n"
			             :
			             : "r"(batch)
			             : "memory");
		};
		const auto nextAxis = [] {
			asm volatile("vmr32.xyzw  $vf24, $vf24\n"
			             "vmr32.xyzw  $vf25, $vf25\n"
			             : :);
		};
#else
		const Vector3 start = matrix.GetOrigin() - MakeVector3(cam.x, cam.y, cam.z);
		place.origin = cam.Turn(start);
		place.depth = depthScale;
		Vector3 middle = place.origin, reach = MakeVector3(0.f, 0.f, 0.f);
		float both[2][3];
		const float perLength = 1.f / matrix.GetAxis(0).GetLength();
		for (int i = 0; i < 3; i++) {
			const Vector3 axis = matrix.GetAxis(i);
			place.axes[i] = cam.Turn(axis);
			place.origin += place.axes[i] * model.shape.first[i];
			middle += place.axes[i] * model.shape.middle[i];
			const Vector3 half = place.axes[i] * model.shape.half[i];
			reach += MakeVector3(fabsf(half.x), fabsf(half.y), fabsf(half.z));
			eyes[i] = static_cast<int>(Bias - model.shape.first[i] -
			                           Vector3::Dot(axis, start) * perLength * perLength);
			const float light = (axis.y + axis.z) * perLength * (Sides * Sun);
			both[0][i] = Middle - light;
			both[1][i] = Middle + light;
		}
		const float besideX = fabsf(middle.x), besideY = fabsf(middle.y);
		const float furthest = middle.z + reach.z, closest = middle.z - reach.z;
		if (furthest < NearClip || besideX - reach.x > furthest * view.picture[0] ||
		    besideY - reach.y > furthest * view.picture[1])
			return;
		simple = closest >= view.nearestForGuard[2] && besideX + reach.x <= closest * view.guard[0] &&
		         besideY + reach.y <= closest * view.guard[1];

		const Atmosphere::Seen &seen =
		  atmosphere.GetFog(sqrtf(start.x * start.x + start.y * start.y));
		int axis = 0;
		const auto shade = [&](ModelBatch *batch, int side) {
			const float *const part = &seen.r;
			for (int i = 0; i < 3; i++) {
				batch->fog[i] = view.fogColor[i] - view.fogColor[i] * part[i];
				batch->light[i] =
				  std::min(both[side][axis] * view.light[i] * part[i],
				           (255.f - batch->fog[i]) *
				             std::min(view.perCustom[i], model.shape.perBrightest[i]));
				batch->custom[i] = view.custom[i] * batch->light[i];
			}
			batch->alpha = 0x80;
		};
		const auto nextAxis = [&] { axis++; };
#endif

		ModelBatch clipped[6];
		ModelBatch *const first = simple ? batches.Reserve(6) : clipped, *batch = first;
		for (int i = 0; i < 3; i++, nextAxis()) {
			const int across = Model::Across(i), eye = eyes[i] - Bias;
			for (int side = 0; side < 2; side++) {
				const Model::Four *from = model.fours.data() + model.first[i * 2 + side],
				                  *to = model.fours.data() + model.first[i * 2 + side + 1];
				if (from == to)
					continue;
				if (side) {
					if (from->faces[0].first[across] > eye)
						continue;
					while (to[-1].faces[0].first[across] > eye)
						to--;
				} else {
					if (to[-1].faces[3].first[across] <= eye)
						continue;
					while (from->faces[3].first[across] <= eye)
						from++;
				}
				shade(batch, side);
				batch->faces = from->faces;
				batch->count = static_cast<int>(to - from) * 4;
				// a hair larger, to cover the cracks between merged faces of different sizes
				batch->spread = 0.02f;
				batch->place = static_cast<uint16_t>(places.GetCount());
				batch->axis = static_cast<uint8_t>(i);
				batch->brief = false;
				batch++;
			}
		}
		if (atmosphere.IsNight()) {
			const Vector3 at = matrix.GetOrigin();
			const float dx = at.x - cam.x, dy = at.y - cam.y;
			const float glow = atmosphere.GetFog(sqrtf(dx * dx + dy * dy)).glow;
			for (ModelBatch *b = first; b != batch; b++)
				b->alpha = ModelBatch::NightAlpha + glow * 128.f;
		}
		if (simple) {
			batches.Add(static_cast<int>(batch - first));
			places.Add(1);
			return;
		}
		// `AddFaces` makes places, too
		const ModelPlace here = place;
		for (const ModelBatch *b = first; b != batch; b++)
			AddFaces(b->faces, b->count, here, *b);
	}

	void ModelRenderer::AddBrief(const std::vector<ModelFace> &faces, const ModelPlace &place,
	                             ModelBatch batch) {
		const int count = static_cast<int>(faces.size()), fours = (count + 3) / 4;
		if (!count || numBrief + fours > MaxBrief)
			return;
		ModelFace *const to = brief[numBrief].faces;
		std::copy(faces.begin(), faces.end(), to);
		if (batch.alpha < 0x80) {
			// Must not be drawn twice, so there is something without any size instead. It is at
			// a corner of the last face, because the GS can draw what is there.
			ModelFace none = faces.back();
			std::copy(none.first, none.first + 3, none.last);
			std::fill(to + count, to + fours * 4, none);
		} else {
			std::fill(to + count, to + fours * 4, faces.back());
		}
		numBrief += fours;
		batch.faces = to;
		batch.count = fours * 4;
		batch.brief = true;
		batch.place = static_cast<uint16_t>(places.GetCount());
		places.Add(place);
		batches.Add(batch);
	}

	ModelRenderer::Seen ModelRenderer::CheckBox(const ModelPlace &place, const float (&low)[3],
	                                            const float (&high)[3]) const {
		// how far the corners can be from the middle, along the axes of the camera
		Vector3 middle = place.origin, reach = MakeVector3(0, 0, 0);
		for (int i = 0; i < 3; i++) {
			middle += place.axes[i] * ((low[i] + high[i]) * .5f);
			const Vector3 half = place.axes[i] * ((high[i] - low[i]) * .5f);
			reach += MakeVector3(fabsf(half.x), fabsf(half.y), fabsf(half.z));
		}
		const float furthest = middle.z + reach.z, closest = middle.z - reach.z;
		const float besideX = fabsf(middle.x), besideY = fabsf(middle.y);
		if (furthest < NearClip || besideX - reach.x > furthest * cam.tanX ||
		    besideY - reach.y > furthest * cam.tanY)
			return Seen::Nothing;
		const float edgeX = cam.tanX * (GuardBand / (ViewW * 0.5f)),
		            edgeY = cam.tanY * (GuardBand / MostLines / (ViewH * 0.5f));
		return closest > std::max(+NearClip, depthScale) * 1.02f &&
		           besideX + reach.x < closest * edgeX && besideY + reach.y < closest * edgeY
		         ? Seen::All
		         : Seen::Part;
	}

	void ModelRenderer::AddSimple(const ModelFace *faces, int count, const ModelPlace &place,
	                              const ModelBatch &batch) {
		const int last = places.GetCount() - 1;
		if (last < 0 || std::memcmp(places.Get() + last, &place, sizeof(place)))
			places.Add(place);
		ModelBatch &added = *batches.Reserve(1);
		added = batch;
		added.faces = faces;
		added.count = count;
		added.place = static_cast<uint16_t>(places.GetCount() - 1);
		batches.Add(1);
	}

	void ModelRenderer::AddFaces(const ModelFace *face, int count, const ModelPlace &place,
	                             const ModelBatch &batch) {
		static std::vector<ModelFace> simple;
		simple.clear();
		const ViewClipper clipper(cam, NearClip);
		// `Model::Axis`
		const Vector3 &alongX = place.axes[batch.axis == 1 ? 1 : 0],
		              &alongY = place.axes[batch.axis == 1 ? 0 : 1], &alongZ = place.axes[2];
		const bool flat = batch.axis == 2;
		const float closest = std::max(+NearClip, depthScale) * 1.02f;
		const float edgeX = cam.tanX * (GuardBand / (ViewW * 0.5f)),
		            edgeY = cam.tanY * (GuardBand / MostLines / (ViewH * 0.5f));
		for (const ModelFace *const first = face, *const end = face + count; face != end; face++) {
			if (face != first && end - face < 4 && !std::memcmp(face, face - 1, sizeof(*face)))
				continue; // only there for DMA
			const float s = batch.spread;
			const float x0 = face->first[0] - (flat ? s : 0.f), x1 = face->last[0] + (flat ? s : 0.f);
			const float y0 = face->first[1] - s, y1 = face->last[1] + s;
			const float z0 = face->first[2] - (flat ? 0.f : s), z1 = face->last[2] + (flat ? 0.f : s);
			const Vector3 a = place.origin + alongX * x0 + alongY * y0 + alongZ * z0;
			const Vector3 u = alongY * (y1 - y0), v = alongX * (x1 - x0) + alongZ * (z1 - z0);
			// Most faces of such a model are in front of the eye all the same.
			const float ahead = a.z + fminf(u.z, 0.f) + fminf(v.z, 0.f);
			if (ahead > closest && fabsf(a.x) + fabsf(u.x) + fabsf(v.x) < ahead * edgeX &&
			    fabsf(a.y) + fabsf(u.y) + fabsf(v.y) < ahead * edgeY) {
				simple.push_back(*face);
				continue;
			}
			const Vector3 b = a + u, c = b + v, d = a + v;
			const auto shade = [&](int i, uint8_t color) {
				return static_cast<uint32_t>(color * batch.light[i] +
				                             (face->custom ? batch.custom[i] : 0.f) + batch.fog[i]);
			};
			const uint32_t color = RGBA(shade(0, face->r), shade(1, face->g), shade(2, face->b), batch.alpha);

			Corner polygon[MaxClipped] = {{a.x, a.y, a.z, 0.f, 0.f},
			                              {b.x, b.y, b.z, 0.f, 0.f},
			                              {c.x, c.y, c.z, 0.f, 0.f},
			                              {d.x, d.y, d.z, 0.f, 0.f}};
			const int n = clipper.Clip(polygon, 4);
			SolidVertex projected[MaxClipped];
			for (int i = 0; i < n; i++)
				projected[i] =
				  Project(MakeVector3(polygon[i].right, polygon[i].down, polygon[i].ahead), color);
			for (int i = 2; i < n; i++) {
				triangles.push_back(projected[0]);
				triangles.push_back(projected[i - 1]);
				triangles.push_back(projected[i]);
			}
		}
		AddBrief(simple, place, batch);
	}

	void ModelRenderer::AddDot(Vector3 position, float size, uint32_t color) {
		const Vector3 v = cam.ToView(position);
		if (v.z < 0.2f || fabsf(v.x) > v.z * cam.tanX * 1.4f || fabsf(v.y) > v.z * cam.tanY * 1.4f)
			return;
		float x, y;
		cam.ViewToScreen(v, x, y);
		const float q = 1.f / v.z;
		const float w = std::max(size * 0.5f * q * (ViewW * 0.5f) / cam.tanX, 1.f);
		const float h = std::max(size * 0.5f * q * (ViewH * 0.5f) / cam.tanY, 1.f);
		const float depth = std::min(q * depthScale, 1.f);
		color = atmosphere.Fog(RGBA(static_cast<uint32_t>((color & 0xff) * view.light[0]),
		                            static_cast<uint32_t>(((color >> 8) & 0xff) * view.light[1]),
		                            static_cast<uint32_t>(((color >> 16) & 0xff) * view.light[2]),
		                            color >> 24),
		                       sqrtf(v.x * v.x + v.z * v.z));
		const SolidVertex corners[4] = {{x - w, y - h, depth, color},
		                                {x + w, y - h, depth, color},
		                                {x - w, y + h, depth, color},
		                                {x + w, y + h, depth, color}};
		for (int i : {0, 1, 2, 2, 1, 3})
			triangles.push_back(corners[i]);
	}

	void ModelRenderer::AddLine(Vector3 a, Vector3 b, float width, uint32_t color) {
		Vector3 from = cam.ToView(a), to = cam.ToView(b);
		if (from.z < NearClip && to.z < NearClip)
			return;
		if (from.z < NearClip)
			from += (to - from) * ((NearClip - from.z) / (to.z - from.z));
		if (to.z < NearClip)
			to += (from - to) * ((NearClip - to.z) / (from.z - to.z));

		float x0, y0, x1, y1;
		cam.ViewToScreen(from, x0, y0);
		cam.ViewToScreen(to, x1, y1);
		// clip to somewhat more than the picture: the GS only takes 2048 pixels each way
		const float dx = x1 - x0, dy = y1 - y0;
		float start = 0.f, end = 1.f;
		auto clip = [&](float position, float delta, float lo, float hi) {
			if (delta == 0.f) {
				if (position < lo || position > hi)
					end = -1.f;
				return;
			}
			const float t0 = (lo - position) / delta, t1 = (hi - position) / delta;
			start = std::max(start, std::min(t0, t1));
			end = std::min(end, std::max(t0, t1));
		};
		clip(x0, dx, -32.f, ViewW + 32.f);
		clip(y0, dy, -32.f, ViewH + 32.f);
		if (start >= end)
			return;

		const float length = sqrtf(dx * dx + dy * dy);
		if (length < 0.01f)
			return;
		const float nx = -dy / length * width * 0.5f, ny = dx / length * width * 0.5f;
		// 1/z is linear along the line in the picture
		const float q0 = std::min(depthScale / from.z, 1.f), q1 = std::min(depthScale / to.z, 1.f);
		const float xs = x0 + dx * start, ys = y0 + dy * start, qs = q0 + (q1 - q0) * start;
		const float xe = x0 + dx * end, ye = y0 + dy * end, qe = q0 + (q1 - q0) * end;
		const SolidVertex corners[4] = {{xs - nx, ys - ny, qs, color},
		                                {xs + nx, ys + ny, qs, color},
		                                {xe - nx, ye - ny, qe, color},
		                                {xe + nx, ye + ny, qe, color}};
		for (int i : {0, 1, 2, 2, 1, 3})
			triangles.push_back(corners[i]);
	}
} // namespace ps2
