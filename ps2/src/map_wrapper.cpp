// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Floating-block detection with the same interface as
// `Client/GameMapWrapper.cpp`. That file keeps one link byte per voxel (16 MiB)
// and builds it for the whole map on load. Here nothing is kept: when blocks are
// removed, we search outwards from their neighbours for a path to the ground.

#include <algorithm>
#include <cstdint>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/PS2BlockTable.h>

namespace spades {
	namespace client {
		namespace {
			/** A structure bigger than this is taken to be standing on the ground. */
			constexpr std::size_t SearchLimit = 20000;
		} // namespace

		GameMapWrapper::GameMapWrapper(GameMap &mp)
		    : map(mp), width(mp.Width()), height(mp.Height()), depth(mp.Depth()) {}
		GameMapWrapper::~GameMapWrapper() {}
		void GameMapWrapper::Rebuild() {}

		void GameMapWrapper::AddBlock(int x, int y, int z, uint32_t color) {
			map.Set(x, y, z, true, color);
		}

		std::vector<CellPos> GameMapWrapper::RemoveBlocks(const std::vector<CellPos> &cells) {
			for (const CellPos &c : cells)
				map.Set(c.x, c.y, c.z, false, 0);

			std::vector<CellPos> floating;
			// every block that has been seen, with the number of the search that found it
			PS2BlockTable seen;
			std::vector<bool> stands;
			// one stack per height, so that a search heads downwards first: where each has its
			// top in `open`, and each block there what is below it
			struct Open {
				CellPos block;
				int below;
			};
			std::vector<Open> open;
			int tops[64];
			open.reserve(1024);

			auto search = [&](int sx, int sy, int sz) {
				if (sx < 0 || sy < 0 || sz < 0 || sx >= width || sy >= height || sz >= depth ||
				    !map.IsSolid(sx, sy, sz))
					return;
				const int number = static_cast<int>(stands.size());
				if (seen.Add(PS2BlockTable::Pack(sx, sy, sz), number) >= 0)
					return;

				const std::size_t numBefore = floating.size();
				open.assign(1, Open{CellPos(sx, sy, sz), -1});
				std::fill(tops, tops + 64, -1);
				tops[sz] = 0;
				int deepest = sz;
				bool grounded = false;

				while (!grounded) {
					while (deepest >= 0 && tops[deepest] < 0)
						deepest--;
					if (deepest < 0)
						break; // ran out of blocks without reaching the ground
					const CellPos p = open[tops[deepest]].block;
					tops[deepest] = open[tops[deepest]].below;
					floating.push_back(p);

					if (p.z >= depth - 2 || floating.size() - numBefore > SearchLimit) {
						grounded = true;
						break;
					}

					const int next[6][3] = {{p.x - 1, p.y, p.z}, {p.x + 1, p.y, p.z},
					                        {p.x, p.y - 1, p.z}, {p.x, p.y + 1, p.z},
					                        {p.x, p.y, p.z - 1}, {p.x, p.y, p.z + 1}};
					for (const auto &n : next) {
						if (n[0] < 0 || n[1] < 0 || n[2] < 0 || n[0] >= width ||
						    n[1] >= height || n[2] >= depth)
							continue;
						if (!map.IsSolid(n[0], n[1], n[2]))
							continue;
						const int before = seen.Add(PS2BlockTable::Pack(n[0], n[1], n[2]), number);
						if (before >= 0) {
							if (before != number && stands[before]) {
								grounded = true;
								break;
							}
							continue;
						}
						open.push_back(Open{CellPos(n[0], n[1], n[2]), tops[n[2]]});
						tops[n[2]] = static_cast<int>(open.size()) - 1;
						if (n[2] > deepest)
							deepest = n[2];
					}
				}

				stands.push_back(grounded);
				if (grounded)
					floating.resize(numBefore);
			};

			for (const CellPos &c : cells) {
				search(c.x - 1, c.y, c.z);
				search(c.x + 1, c.y, c.z);
				search(c.x, c.y - 1, c.z);
				search(c.x, c.y + 1, c.z);
				search(c.x, c.y, c.z - 1);
				search(c.x, c.y, c.z + 1);
			}
			return floating;
		}
	} // namespace client
} // namespace spades
