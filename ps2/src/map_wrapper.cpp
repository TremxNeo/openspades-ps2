// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Floating-block detection with the same interface as
// `Client/GameMapWrapper.cpp`. That file keeps one link byte per voxel (16 MiB)
// and builds it for the whole map on load. Here nothing is kept: when blocks are
// removed, we search outwards from their neighbours for a path to the ground.

#include <cstdint>
#include <unordered_set>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>

namespace spades {
	namespace client {
		namespace {
			/** A structure bigger than this is taken to be standing on the ground. */
			constexpr std::size_t SearchLimit = 20000;

			inline uint32_t Pack(int x, int y, int z) {
				return static_cast<uint32_t>(x) | (static_cast<uint32_t>(y) << 9) |
				       (static_cast<uint32_t>(z) << 18);
			}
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
			std::unordered_set<uint32_t> floatingSet, groundedSet;

			auto search = [&](int sx, int sy, int sz) {
				if (sx < 0 || sy < 0 || sz < 0 || sx >= width || sy >= height || sz >= depth)
					return;
				const uint32_t start = Pack(sx, sy, sz);
				if (!map.IsSolid(sx, sy, sz) || floatingSet.count(start) ||
				    groundedSet.count(start))
					return;

				std::unordered_set<uint32_t> visited{start};
				std::vector<CellPos> found;
				// one stack per height, so that the search heads downwards first
				std::vector<CellPos> open[64];
				open[sz].push_back(CellPos(sx, sy, sz));
				int deepest = sz;
				bool grounded = false;

				while (!grounded) {
					while (deepest >= 0 && open[deepest].empty())
						deepest--;
					if (deepest < 0)
						break; // ran out of blocks without reaching the ground
					const CellPos p = open[deepest].back();
					open[deepest].pop_back();
					found.push_back(p);

					if (p.z >= depth - 2 || found.size() > SearchLimit) {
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
						const uint32_t key = Pack(n[0], n[1], n[2]);
						if (groundedSet.count(key)) {
							grounded = true;
							break;
						}
						if (!visited.insert(key).second)
							continue;
						open[n[2]].push_back(CellPos(n[0], n[1], n[2]));
						if (n[2] > deepest)
							deepest = n[2];
					}
				}

				if (grounded) {
					groundedSet.insert(visited.begin(), visited.end());
				} else {
					floatingSet.insert(visited.begin(), visited.end());
					floating.insert(floating.end(), found.begin(), found.end());
				}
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
