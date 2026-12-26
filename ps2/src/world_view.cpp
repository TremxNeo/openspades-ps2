// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "world_view.h"

#include <algorithm>
#include <cmath>

#include "clip.h"

namespace ps2 {
	namespace {
		constexpr float NearClip = 0.02f;
		/** How far a face can go down from the block where it starts. */
		constexpr int LargestUp = FaceSize::MostUp - 1;

		/** Two waves, 0 to 15 together. */
		void MakeWaves(uint8_t (&waves)[BlockScene::NumWaves], float time) {
			float a[8], b[8];
			for (int i = 0; i < 8; i++) {
				a[i] = sinf(i * 0.785398f + time * 1.6f);
				b[i] = sinf(i * 0.785398f - time * 2.3f);
			}
			for (int i = 0; i < BlockScene::NumWaves; i++)
				waves[i] = static_cast<uint8_t>(8.f + (a[i & 7] * 4.f + b[(i >> 3 & 3) * 2] * 3.5f));
		}

		/** Corners of the faces, for each side: two, and then the two next to those. */
		constexpr uint8_t SideCorners[NumBlockSides][4][3] = {
		  {{0, 0, 0}, {0, 1, 0}, {0, 1, 1}, {0, 0, 1}}, {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 1, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}};
	} // namespace

	void WorldView::SetGrass(bool on, float some, float time) {
		if (!on)
			grass.reset();
		else if (!grass)
			grass.reset(new Grass());
		if (grass)
			grass->SetTime(time);
		plenty = some;
	}

	void WorldView::Prepare(const Camera &cam, float fogDistance, float waveTime) {
		mesh.Update(spades::MakeVector3(cam.x, cam.y, cam.z), fogDistance);
		batches.clear();
		tops.clear();
		water.clear();
		scene.cam = cam;
		scene.atmosphere = atmosphere;
		if (waveTime >= 0.f)
			MakeWaves(scene.waves, waveTime);
		else
			std::fill_n(scene.waves, +BlockScene::NumWaves, 0);

		// from blocks to pixels, before the division by the distance
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;
		constexpr float Size = BlockMesh::Size;
		const spades::Vector3 alongX = {-cam.sinYaw * scaleX, -cam.cosYaw * cam.sinPitch * scaleY,
		                                cam.cosYaw * cam.cosPitch},
		                      alongY = {cam.cosYaw * scaleX, -cam.sinYaw * cam.sinPitch * scaleY,
		                                cam.sinYaw * cam.cosPitch},
		                      alongZ = {0.f, cam.cosPitch * scaleY, cam.sinPitch};
		// a little more than the picture, because samples are not taken at the same place
		constexpr float HalfW = ViewW * 0.5f + 2.f, HalfH = ViewH * 0.5f + 2.f;

		// Each of these is negative on the other side of an edge of the picture. For a chunk,
		// only its corner that is furthest inside matters, which is always the same one.
		struct Plane {
			float x, y, z, most;
		};
		const auto makePlane = [&](float right, float down, float ahead, float offset) {
			Plane p;
			p.x = alongX.x * right + alongX.y * down + alongX.z * ahead;
			p.y = alongY.x * right + alongY.y * down + alongY.z * ahead;
			p.z = alongZ.x * right + alongZ.y * down + alongZ.z * ahead;
			p.most = offset + std::max(p.x, 0.f) * Size + std::max(p.y, 0.f) * Size;
			return p;
		};
		enum { Left, Right, Behind, Upper, Lower, NumPlanes };
		const Plane planes[NumPlanes] = {
		  makePlane(1.f, 0.f, HalfW, 0.f), makePlane(-1.f, 0.f, HalfW, 0.f),
		  makePlane(0.f, 0.f, 1.f, -NearClip), makePlane(0.f, 1.f, HalfH, 0.f),
		  makePlane(0.f, -1.f, HalfH, 0.f)};
		// The same for what `NeedsClipping` says, where the corner that is furthest outside
		// matters.
		constexpr float Margin = 1.05f, Limit = GuardBand / Margin;
		const Plane guards[] = {
		  makePlane(1.f, 0.f, Limit, 0.f), makePlane(-1.f, 0.f, Limit, 0.f),
		  makePlane(0.f, 0.f, 1.f, -0.5f * Margin), makePlane(0.f, MostLines, Limit, 0.f),
		  makePlane(0.f, -MostLines, Limit, 0.f)};

		waterArea.Clear();
		if (grass)
			grass->Clear();
		scene.grass = grass.get();
		horizon.Follow(mesh.GetSurface(), cam, fogDistance);
		const float highestZ = static_cast<float>(mesh.GetHighestZ());

		const int ex = static_cast<int>(floorf(cam.x)) >> 4, ey = static_cast<int>(floorf(cam.y)) >> 4;
		const float originX = static_cast<float>(ex * BlockMesh::Size) - cam.x,
		            originY = static_cast<float>(ey * BlockMesh::Size) - cam.y;
		for (const BlockMesh::Offset &o : mesh.GetOffsets()) {
			const float x0 = originX + static_cast<float>(o.x * BlockMesh::Size),
			            y0 = originY + static_cast<float>(o.y * BlockMesh::Size);
			const float x1 = x0 + Size, y1 = y0 + Size;
			const float dx = x0 > 0.f ? x0 : x1 < 0.f ? x1 : 0.f;
			const float dy = y0 > 0.f ? y0 : y1 < 0.f ? y1 : 0.f;
			if (dx * dx + dy * dy > fogDistance * fogDistance)
				continue;

			// Which part of it can be in view? This says so for every edge of the picture.
			float z0 = highestZ, z1 = 64.f;
			const auto cut = [&](const Plane &p) {
				const float at = p.x * x0 + p.y * y0 + p.most, up = at + p.z * (z0 - cam.z),
				            down = at + p.z * (z1 - cam.z);
				if (up < 0.f && down < 0.f)
					return false;
				if (up < 0.f)
					z0 = cam.z - at / p.z;
				else if (down < 0.f)
					z1 = cam.z - at / p.z;
				return true;
			};
			if (!cut(planes[Left]) || !cut(planes[Right]) || !cut(planes[Behind]) ||
			    !cut(planes[Upper]) || !cut(planes[Lower]))
				continue;
			z1 = std::min(z1, horizon.GetHidden(x0, y0, Size));
			if (z0 >= z1)
				continue;
			const BlockMesh::Chunk &chunk = mesh.Get(ex + o.x, ey + o.y);
			z0 = std::max(z0, static_cast<float>(chunk.top));
			if (z0 >= z1)
				continue;

			// A face belongs to where it starts, and can reach down from there.
			const int from = std::max(static_cast<int>(z0) - LargestUp, 0) / BlockMesh::BandSize,
			          to = (static_cast<int>(ceilf(z1)) + BlockMesh::BandSize - 1) / BlockMesh::BandSize;
			constexpr int NumBands = 64 / BlockMesh::BandSize;
			const float highest = static_cast<float>(from * BlockMesh::BandSize) - cam.z,
			            lowest = static_cast<float>(
			                       std::min(to * BlockMesh::BandSize + LargestUp, 64)) - cam.z;

			bool near = false;
			for (const Plane &p : guards) {
				const float least = p.x * x0 + p.y * y0 + p.most - (fabsf(p.x) + fabsf(p.y)) * Size +
				                    std::min(p.z * highest, p.z * lowest);
				near |= least < 0.f;
			}
			float top = -ViewH, bottom = ViewH;
			if (!near) {
				// the rows of the picture that it is in
				top = 1.e+9f;
				bottom = -1.e+9f;
				for (int i = 0; i < 4; i++) {
					const float x = (i & 1) ? x1 : x0, y = (i & 2) ? y1 : y0;
					const float down = alongX.y * x + alongY.y * y, ahead = alongX.z * x + alongY.z * y;
					for (const float z : {highest, lowest}) {
						const float row = (down + alongZ.y * z) / (ahead + alongZ.z * z);
						top = std::min(top, row);
						bottom = std::max(bottom, row);
					}
				}
			}

			// Half of the GS's smallest step, at the far end of the chunk. More would make thin
			// lines out of faces that one sees from the edge.
			const float farX = std::max(-x0, x1), farY = std::max(-y0, y1);
			const float spread =
			  near ? 0.0005f : sqrtf(farX * farX + farY * farY) * 0.03f / scaleX;

			const auto add = [&](std::vector<BlockBatch> &list, BlockSide side, bool faced) {
				const int i = static_cast<int>(side);
				if (!faced || !chunk.count[i])
					return;
				const int first = chunk.above[i][from],
				          end = to < NumBands ? chunk.above[i][to] : chunk.count[i];
				if (first < end)
					list.push_back({chunk.faces + chunk.first[i] + first, end - first, side, near, x0,
					                y0, spread, top + ViewH * 0.5f, bottom + ViewH * 0.5f});
			};
			add(batches, BlockSide::West, x1 - 1.f > 0.f);
			add(batches, BlockSide::East, x0 + 1.f < 0.f);
			add(batches, BlockSide::North, y1 - 1.f > 0.f);
			add(batches, BlockSide::South, y0 + 1.f < 0.f);
			add(batches, BlockSide::Bottom, chunk.top + 1.f < cam.z);
			// VU1 needs another table for each of these
			add(tops, BlockSide::Top, true);
			add(water, BlockSide::Water, true);
			if (chunk.count[static_cast<int>(BlockSide::Water)] &&
			    dx * dx + dy * dy < WaterArea::Reach * WaterArea::Reach)
				waterArea.AddPart((ex + o.x) * BlockMesh::Size, (ey + o.y) * BlockMesh::Size);
			if (grass && chunk.count[static_cast<int>(BlockSide::Top)] &&
			    dx * dx + dy * dy < +Grass::Reach * +Grass::Reach)
				grass->AddPart(cam, mesh.GetSurface(), (ex + o.x) * BlockMesh::Size,
				               (ey + o.y) * BlockMesh::Size, plenty);
		}
		batches.insert(batches.end(), tops.begin(), tops.end());
		batches.insert(batches.end(), water.begin(), water.end());
		scene.batches = batches.data();
		scene.count = static_cast<int>(batches.size());

		nearFaces.clear();
		AddNearFaces(cam);
		scene.nearFaces = nearFaces.data();
		scene.nearCount = static_cast<int>(nearFaces.size());

		scene.water = waveTime >= 0.f ? &waterArea : nullptr;
		if (scene.water)
			waterArea.Find(cam, mesh.GetSurface(), waveTime);
	}

	void WorldView::AddNearFaces(const Camera &cam) {
		// further than any face that `Gfx` leaves out and that can be seen
		const int reach = cam.tanY < 0.4f ? 5 : 3;
		const int eyeX = static_cast<int>(floorf(cam.x)), eyeY = static_cast<int>(floorf(cam.y)),
		          eyeZ = static_cast<int>(floorf(cam.z));
		const int first = std::max(eyeZ - reach, 0), last = std::min(eyeZ + reach, 63);
		if (first > last)
			return;
		const uint64_t mask = (~0ULL >> (63 - (last - first))) << first;
		const ViewClipper clipper(cam, NearClip);
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;

		for (int y = eyeY - reach; y <= eyeY + reach; y++)
			for (int x = eyeX - reach; x <= eyeX + reach; x++)
				mesh.ForEachFace(x, y, mask, [&](int z, BlockSide side, uint32_t color) {
					switch (side) {
						case BlockSide::West: if (x <= cam.x) return; break;
						case BlockSide::East: if (x + 1.f >= cam.x) return; break;
						case BlockSide::North: if (y <= cam.y) return; break;
						case BlockSide::South: if (y + 1.f >= cam.y) return; break;
						case BlockSide::Bottom: if (z + 1.f >= cam.z) return; break;
						default: if (z <= cam.z) return;
					}
					// the axis that the face looks along
					const int across = side == BlockSide::West || side == BlockSide::East     ? 0
					                   : side == BlockSide::North || side == BlockSide::South ? 1
					                                                                          : 2;
					Corner polygon[MaxClipped];
					bool needed = false;
					for (int i = 0; i < 4; i++) {
						const auto &corner = SideCorners[static_cast<int>(side)][i];
						// VU1 rounds a little differently. A hair more covers the gaps
						// where its faces meet these, as `BlockBatch::spread` does.
						const auto place = [&](int axis) {
							constexpr float More = 0.001f;
							return axis == across ? corner[axis] : corner[axis] ? 1.f + More : -More;
						};
						const spades::Vector3 v = cam.ToView(spades::MakeVector3(
						  static_cast<float>(x) + place(0), static_cast<float>(y) + place(1),
						  static_cast<float>(z) + place(2)));
						polygon[i] = {v.x, v.y, v.z, 0.f, 0.f};
						if (NeedsClipping(v.x * scaleX, v.y * scaleY * MostLines, v.z, 1.05f))
							needed = true;
					}
					if (!needed)
						return;
					const int n = clipper.Clip(polygon, 4);
					if (n < 3)
						return;
					const float dx = x + 0.5f - cam.x, dy = y + 0.5f - cam.y;
					const Atmosphere::Seen *const table = side == BlockSide::Water ? atmosphere->water
					                                      : side == BlockSide::Top ? atmosphere->ground
					                                                               : atmosphere->sides;
					color = atmosphere->Fog(color, table, sqrtf(dx * dx + dy * dy));
					SolidVertex projected[MaxClipped];
					for (int i = 0; i < n; i++) {
						const float q = 1.f / polygon[i].ahead;
						projected[i] = {ViewW * 0.5f + polygon[i].right * q * scaleX,
						                ViewH * 0.5f + polygon[i].down * q * scaleY,
						                std::min(q * WorldDepth, 1.f), color};
					}
					for (int i = 2; i < n; i++) {
						nearFaces.push_back(projected[0]);
						nearFaces.push_back(projected[i - 1]);
						nearFaces.push_back(projected[i]);
					}
				});
	}
} // namespace ps2
