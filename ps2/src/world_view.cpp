// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "world_view.h"

#include <algorithm>
#include <cmath>

#include "clip.h"

namespace ps2 {
	namespace {
		/** The GS gets up to this many lines for the 448 of the layout. */
		constexpr float MostLines = 720.f / ViewH;
		constexpr float NearClip = 0.02f;

		/** Two waves, 0 to 15 together. */
		void MakeWaves(uint8_t (&waves)[BlockScene::NumWaves], float time) {
			float a[8], b[8];
			for (int i = 0; i < 8; i++) {
				a[i] = sinf(i * 0.785398f + time * 1.6f);
				b[i] = sinf(i * 0.785398f - time * 2.3f);
			}
			for (int i = 0; i < BlockScene::NumWaves; i++)
				waves[i] = static_cast<uint8_t>(8.f + (a[i & 7] * 4.f + b[i >> 3] * 3.5f));
		}

		/** Corners of the faces, for each side: two, and then the two next to those. */
		constexpr uint8_t SideCorners[NumBlockSides][4][3] = {
		  {{0, 0, 0}, {0, 1, 0}, {0, 1, 1}, {0, 0, 1}}, {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 1, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
		  {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}};
	} // namespace

	void WorldView::Prepare(const Camera &cam, float fogDistance, float waveTime) {
		mesh.Update(spades::MakeVector3(cam.x, cam.y, cam.z), fogDistance);
		batches.clear();
		scene.cam = cam;
		scene.atmosphere = atmosphere;
		if (waveTime >= 0.f)
			MakeWaves(scene.waves, waveTime);
		else
			std::fill_n(scene.waves, +BlockScene::NumWaves, 0);

		// from blocks to pixels, before the division by the distance
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;
		const float size = BlockMesh::Size;
		const spades::Vector3 alongX = {-cam.sinYaw * scaleX, -cam.cosYaw * cam.sinPitch * scaleY,
		                                cam.cosYaw * cam.cosPitch},
		                      alongY = {cam.cosYaw * scaleX, -cam.sinYaw * cam.sinPitch * scaleY,
		                                cam.sinYaw * cam.cosPitch},
		                      alongZ = {0.f, cam.cosPitch * scaleY, cam.sinPitch};
		// a little more than the picture, because samples are not taken at the same place
		constexpr float HalfW = ViewW * 0.5f + 2.f, HalfH = ViewH * 0.5f + 2.f;

		const int ex = static_cast<int>(floorf(cam.x)) >> 4, ey = static_cast<int>(floorf(cam.y)) >> 4;
		for (const BlockMesh::Offset &o : mesh.GetOffsets()) {
			const int cx = ex + o.x, cy = ey + o.y;
			const float x0 = static_cast<float>(cx * BlockMesh::Size) - cam.x,
			            y0 = static_cast<float>(cy * BlockMesh::Size) - cam.y;
			const float x1 = x0 + size, y1 = y0 + size;
			const float dx = x0 > 0.f ? x0 : x1 < 0.f ? x1 : 0.f;
			const float dy = y0 > 0.f ? y0 : y1 < 0.f ? y1 : 0.f;
			if (dx * dx + dy * dy > fogDistance * fogDistance)
				continue;

			// Is it beside the picture? First by its whole height, because then nothing
			// has to be known about it.
			const BlockMesh::Chunk *chunk = nullptr;
			float top = 1.e+9f, bottom = -1.e+9f;
			bool near = false, visible = false;
			for (int turn = 0; turn < 2; turn++) {
				const float z0 = (turn ? chunk->top : 0) - cam.z, z1 = 64.f - cam.z;
				unsigned beside = 0xff;
				near = false;
				for (int i = 0; i < 8; i++) {
					const spades::Vector3 p = alongX * ((i & 1) ? x1 : x0) +
					                          alongY * ((i & 2) ? y1 : y0) +
					                          alongZ * ((i & 4) ? z1 : z0);
					const float w = p.z * HalfW, h = p.z * HalfH;
					beside &= (p.z < NearClip ? 1U : 0U) | (p.x < -w ? 2U : 0U) |
					          (p.x > w ? 4U : 0U) | (p.y < -h ? 8U : 0U) | (p.y > h ? 16U : 0U);
					if (NeedsClipping(p.x, p.y * MostLines, p.z, 1.05f)) {
						near = true;
					} else if (turn) {
						const float row = p.y / p.z;
						top = std::min(top, row);
						bottom = std::max(bottom, row);
					}
				}
				visible = !beside;
				if (!visible)
					break;
				if (!turn)
					chunk = &mesh.Get(cx, cy);
			}
			if (!visible)
				continue;
			if (near) {
				top = -ViewH;
				bottom = ViewH;
			}

			// Half of the GS's smallest step, at the far end of the chunk. More would make thin
			// lines out of faces that one sees from the edge.
			const float farX = std::max(-x0, x1), farY = std::max(-y0, y1);
			const float spread =
			  near ? 0.0005f : sqrtf(farX * farX + farY * farY) * 0.03f / scaleX;

			auto add = [&](BlockSide side, bool faced) {
				const int i = static_cast<int>(side);
				if (faced && chunk->count[i])
					batches.push_back({chunk->faces + chunk->first[i], chunk->count[i], side, near, x0,
					                   y0, spread, top + ViewH * 0.5f, bottom + ViewH * 0.5f});
			};
			add(BlockSide::West, x1 - 1.f > 0.f);
			add(BlockSide::East, x0 + 1.f < 0.f);
			add(BlockSide::North, y1 - 1.f > 0.f);
			add(BlockSide::South, y0 + 1.f < 0.f);
			add(BlockSide::Bottom, chunk->top + 1.f < cam.z);
			add(BlockSide::Top, true);
			add(BlockSide::Water, true);
		}
		// VU1 needs another table for each of these
		std::stable_sort(batches.begin(), batches.end(), [](const BlockBatch &a, const BlockBatch &b) {
			auto kind = [](BlockSide s) {
				return s == BlockSide::Water ? 2 : s == BlockSide::Top ? 1 : 0;
			};
			return kind(a.side) < kind(b.side);
		});
		scene.batches = batches.data();
		scene.count = static_cast<int>(batches.size());

		nearFaces.clear();
		AddNearFaces(cam);
		scene.nearFaces = nearFaces.data();
		scene.nearCount = static_cast<int>(nearFaces.size());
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
