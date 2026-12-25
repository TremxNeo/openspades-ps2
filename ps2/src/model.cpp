// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include <Core/MemoryStream.h>

#include "clip.h"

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
	std::vector<ModelBatch> ModelRenderer::batches;
	std::vector<ModelPlace> ModelRenderer::places;
	std::vector<ModelFace> ModelRenderer::scratch[2];
	Model::Four ModelRenderer::brief[MaxBrief];
	int ModelRenderer::numBrief = 0;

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
		return box;
	}

	ModelRenderer::ModelRenderer(const Camera &cam, const Atmosphere &atmosphere)
	    : scaleX(ViewW * 0.5f / cam.tanX), scaleY(ViewH * 0.5f / cam.tanY), cam(cam),
	      atmosphere(atmosphere) {
		Clear();
	}

	void ModelRenderer::Add(const Model &model, const Matrix4 &matrix, Vector3 customColor) {
		// model axes and origin in camera space
		ModelPlace place;
		Vector3 worldAxes[3];
		place.origin = cam.ToView(matrix.GetOrigin());
		place.depth = depthScale;
		// half of the box around it, and its middle
		Vector3 half[3], middle = place.origin;
		for (int i = 0; i < 3; i++) {
			worldAxes[i] = matrix.GetAxis(i);
			const Vector3 axis = place.axes[i] = cam.Turn(worldAxes[i]);
			const float low = model.low[i], high = model.high[i];
			const float from = i == 0 ? model.origin.x : i == 1 ? model.origin.y : model.origin.z;
			place.origin += axis * from;
			half[i] = axis * ((high - low) * 0.5f);
			middle += axis * (from + (high + low) * 0.5f);
		}

		// Most models are either wholly in view or not at all.
		const auto reach = [&](float right, float down, float ahead) {
			const auto at = [&](const Vector3 &v) {
				return fabsf(v.x * right + v.y * down + v.z * ahead);
			};
			return at(half[0]) + at(half[1]) + at(half[2]);
		};
		// how far the box goes past the edges, for twice the picture, and for as much as the
		// GS can address
		const float beside[2] = {fabsf(middle.x), fabsf(middle.y)};
		const float side[2] = {middle.x < 0.f ? -1.f : 1.f, middle.y < 0.f ? -1.f : 1.f};
		const float depth = reach(0.f, 0.f, 1.f), closest = middle.z - depth;
		if (middle.z + depth < NearClip ||
		    beside[0] - reach(side[0], 0.f, -cam.tanX) > middle.z * cam.tanX ||
		    beside[1] - reach(0.f, side[1], -cam.tanY) > middle.z * cam.tanY)
			return;
		const float edgeX = cam.tanX * (GuardBand / (ViewW * 0.5f)),
		            edgeY = cam.tanY * (GuardBand / MostLines / (ViewH * 0.5f));
		// more than the largest depth does not fit into the GS's numbers either
		const bool simple = closest > std::max(+NearClip, depthScale) &&
		                    beside[0] + reach(1.f, 0.f, 0.f) < closest * edgeX &&
		                    beside[1] + reach(0.f, 1.f, 0.f) < closest * edgeY;

		const Vector3 away = matrix.GetOrigin() - MakeVector3(cam.x, cam.y, cam.z);
		const Atmosphere::Seen &seen =
		  atmosphere.GetFog(sqrtf(away.x * away.x + away.y * away.y));
		const float *const part = &seen.r;
		const float fog[3] = {static_cast<float>(atmosphere.fogColor.x),
		                      static_cast<float>(atmosphere.fogColor.y),
		                      static_cast<float>(atmosphere.fogColor.z)};
		const float lights[3] = {light.x, light.y, light.z},
		            customs[3] = {customColor.x, customColor.y, customColor.z};
		// brightness as in SWModelRenderer: light from above and one side
		const Vector3 sun = MakeVector3(0.f, -0.707f, -0.707f);

		ModelBatch batch;
		batch.brief = false;
		batch.place = static_cast<uint16_t>(places.size());
		// a hair larger, to cover the cracks between merged faces of different sizes
		batch.spread = 0.02f;
		batch.alpha = 0x80;
		float most[3];
		for (int i = 0; i < 3; i++) {
			batch.fog[i] = fog[i] * (1.f - part[i]);
			most[i] = (255.f - batch.fog[i]) /
			          std::max(static_cast<float>(model.brightest[i]), customs[i] * 255.f);
		}

		for (int direction = 0; direction < 6; direction++) {
			const int axis = direction >> 1;
			// A face is seen from its front if the eye is on that side of its plane.
			const Vector3 &normal = place.axes[axis];
			const float square = Vector3::Dot(normal, normal);
			const float eye = -Vector3::Dot(place.origin, normal) / square;
			const int across = Model::Across(axis);
			const Model::Four *first = model.fours.data() + model.first[direction],
			                  *end = model.fours.data() + model.first[direction + 1];
			if (first == end)
				continue;
			if (direction & 1) {
				if (first->faces[0].first[across] >= eye)
					continue;
				while (end[-1].faces[0].first[across] >= eye)
					end--;
			} else {
				if (end[-1].faces[3].first[across] <= eye)
					continue;
				while (first->faces[3].first[across] <= eye)
					first++;
			}

			const float bright =
			  (192.f + ((direction & 1) ? 62.f : -62.f) * Vector3::Dot(worldAxes[axis], sun) /
			             sqrtf(square)) / 256.f;
			for (int i = 0; i < 3; i++) {
				batch.light[i] = std::min(bright * lights[i] * part[i], most[i]);
				batch.custom[i] = customs[i] * 255.f * batch.light[i];
			}
			batch.axis = static_cast<uint8_t>(axis);
			batch.faces = first->faces;
			batch.count = static_cast<int>(end - first) * 4;
			if (simple)
				batches.push_back(batch);
			else
				AddFaces(batch.faces, batch.count, place, batch);
		}
		if (simple)
			places.push_back(place);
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
		batch.place = static_cast<uint16_t>(places.size());
		places.push_back(place);
		batches.push_back(batch);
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
		if (places.empty() || std::memcmp(&places.back(), &place, sizeof(place)))
			places.push_back(place);
		batches.push_back(batch);
		batches.back().faces = faces;
		batches.back().count = count;
		batches.back().place = static_cast<uint16_t>(places.size() - 1);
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
		color = atmosphere.Fog(RGBA(static_cast<uint32_t>((color & 0xff) * light.x),
		                            static_cast<uint32_t>(((color >> 8) & 0xff) * light.y),
		                            static_cast<uint32_t>(((color >> 16) & 0xff) * light.z),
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
