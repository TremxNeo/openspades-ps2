// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "block_mesh.h"
#include "platform.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

using spades::client::GameMap;

namespace ps2 {
	namespace {
		/** Two waves cross each other, each with 8 steps. */
		inline uint8_t WaveOf(int x, int y) {
			const int a = ((x + 2 * y) >> 1) & 7, b = ((5 * x - 3 * y) >> 1) & 7;
			return static_cast<uint8_t>(a | (b << 3));
		}
	} // namespace

	BlockMesh::BlockMesh(const GameMap &map, SurfaceMap &surface) : map(map), surface(surface) {
		for (int y = -11; y <= 11; y++)
			for (int x = -11; x <= 11; x++)
				if (x * x + y * y <= 11 * 11)
					offsets.push_back({static_cast<int8_t>(x), static_cast<int8_t>(y)});
		std::sort(offsets.begin(), offsets.end(), [](Offset a, Offset b) {
			return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
		});
		surface.SetListener([this](int x, int y) {
			chunks[y / Size * PerSide + x / Size].outdated = true;
		});
	}

	BlockMesh::~BlockMesh() {
		surface.SetListener(nullptr);
		for (Chunk &chunk : chunks)
			std::free(chunk.faces);
		std::free(sea.faces);
		for (const Retired &r : retired)
			std::free(r.faces);
	}

	void BlockMesh::Retire(Chunk &chunk) {
		if (!chunk.faces)
			return;
		retired.push_back({chunk.faces, FramesInUse});
		totalBytes -= chunk.bytes;
		chunk.faces = nullptr;
		std::fill(chunk.count, chunk.count + NumBlockSides, 0);
	}

	void BlockMesh::Clear() {
		for (Chunk &chunk : chunks)
			Retire(chunk);
		Retire(sea);

		const uint32_t water = surface.WaterColor();
		for (auto &list : lists)
			list.clear();
		const uint32_t color = air->Light(water, Atmosphere::Top);
		for (int y = 0; y < Size; y++)
			for (int x = 0; x < Size; x++)
				lists[static_cast<int>(BlockSide::Water)].push_back(
				  {static_cast<uint8_t>(x), static_cast<uint8_t>(y), 63, WaveOf(x, y),
				   static_cast<uint8_t>(color), static_cast<uint8_t>(color >> 8),
				   static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 24)});
		sea.top = 63;
		Store(sea);
	}

	void BlockMesh::Make(int cx, int cy) {
		Chunk &chunk = chunks[cy * PerSide + cx];
		Retire(chunk);
		for (auto &list : lists)
			list.clear();
		int top = 63;
		for (int y = 0; y < Size; y++)
			for (int x = 0; x < Size; x++) {
				const int mx = cx * Size + x, my = cy * Size + y;
				ForEachFace(mx, my, ~0ULL, [&](int z, BlockSide side, uint32_t color) {
					lists[static_cast<int>(side)].push_back(
					  {static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(z),
					   side == BlockSide::Water ? WaveOf(mx, my) : static_cast<uint8_t>(0),
					   static_cast<uint8_t>(color), static_cast<uint8_t>(color >> 8),
					   static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 24)});
				});
				top = std::min(top, SurfaceMap::Top(surface.At(mx, my)));
			}
		chunk.top = static_cast<uint8_t>(top);
		Store(chunk);
	}

	void BlockMesh::Store(Chunk &chunk) {
		uint32_t size = 0;
		for (int i = 0; i < NumBlockSides; i++) {
			chunk.first[i] = size;
			chunk.count[i] = static_cast<uint16_t>(lists[i].size());
			size += (lists[i].size() + 1) & ~1U;
		}
		// The DMA controller takes 16 bytes at a time, and VIF1 reads what is left of
		// the last ones as commands. 0 does nothing.
		chunk.bytes = std::max<uint32_t>((size * sizeof(BlockFace) + 63) & ~63U, 64U);
		chunk.faces = static_cast<BlockFace *>(memalign(64, chunk.bytes));
		if (!chunk.faces)
			throw std::bad_alloc();
		std::memset(static_cast<void *>(chunk.faces), 0, chunk.bytes);
		for (int i = 0; i < NumBlockSides; i++)
			std::copy(lists[i].begin(), lists[i].end(), chunk.faces + chunk.first[i]);
		chunk.outdated = false;
		totalBytes += chunk.bytes;
	}

	void BlockMesh::Update(float eyeX, float eyeY, float radius) {
		for (std::size_t i = 0; i < retired.size();) {
			if (--retired[i].framesLeft > 0) {
				i++;
				continue;
			}
			std::free(retired[i].faces);
			retired[i] = retired.back();
			retired.pop_back();
		}

		if (!mostBytes) {
			// what others may still need, like the picture of the map screen
			constexpr int Reserve = 2560 * 1024;
			const int left = static_cast<int>(std::min<std::size_t>(GetFreeMemory(), 16 << 20));
			mostBytes = static_cast<uint32_t>(
			  std::max(1 << 20, std::min(left + static_cast<int>(totalBytes) - Reserve, 9 << 20)));
			usualBytes = mostBytes / 9 * 7;
		}

		const int ex = static_cast<int>(eyeX) / Size, ey = static_cast<int>(eyeY) / Size;
		const int reach = static_cast<int>(radius) / Size + 2;
		const bool full = totalBytes > usualBytes;
		int furthest = -1, distance = 0;
		auto findFurthest = [&] {
			furthest = -1;
			distance = 0;
			for (int i = 0; i < PerSide * PerSide; i++) {
				const int dx = i % PerSide - ex, dy = i / PerSide - ey;
				if (chunks[i].faces && dx * dx + dy * dy > distance) {
					distance = dx * dx + dy * dy;
					furthest = i;
				}
			}
		};
		if (full)
			findFurthest();

		int toMake = full ? 1 : 2, toUpdate = 4;
		for (const Offset &o : offsets) {
			const int away = o.x * o.x + o.y * o.y;
			if (away > reach * reach || (!toMake && !toUpdate))
				break;
			const int cx = ex + o.x, cy = ey + o.y;
			if (cx < 0 || cy < 0 || cx >= PerSide || cy >= PerSide)
				continue;
			const Chunk &chunk = chunks[cy * PerSide + cx];
			int &budget = chunk.faces ? toUpdate : toMake;
			if (!budget || (chunk.faces ? !chunk.outdated : full && away >= distance))
				continue;
			if (full && !chunk.faces) {
				// this one matters more
				Retire(chunks[furthest]);
				findFurthest();
			}
			Make(cx, cy);
			budget--;
		}

		for (int i = 0; i < 4 && totalBytes > usualBytes; i++) {
			if (!full || i)
				findFurthest();
			if (furthest < 0 || (distance <= reach * reach && totalBytes <= mostBytes))
				break;
			Retire(chunks[furthest]);
		}
	}
} // namespace ps2
