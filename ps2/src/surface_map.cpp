// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "surface_map.h"

using spades::client::GameMap;

namespace ps2 {
	SurfaceMap::SurfaceMap(GameMap &map) : map(map), highestZ(63), waterColor(0x00a5642dU) {
		for (int x = 0; x < map.Width(); x++)
			for (int y = 0; y < map.Height(); y++)
				Rebuild(x, y);

		uint32_t sum[3] = {0, 0, 0}, count = 0;
		for (uint32_t cell : cells)
			if (Top(cell) == 63) {
				for (int i = 0; i < 3; i++)
					sum[i] += (cell >> (i * 8)) & 0xff;
				count++;
			}
		if (count)
			waterColor = (sum[0] / count) | ((sum[1] / count) << 8) | ((sum[2] / count) << 16);

		map.AddListener(this);
	}

	SurfaceMap::~SurfaceMap() { map.RemoveListener(this); }

	void SurfaceMap::GameMapChanged(int x, int y, int, GameMap *) { Rebuild(x, y); }

	void SurfaceMap::Rebuild(int x, int y) {
		const uint64_t solid = map.GetSolidMapWrapped(x, y);
		int top = 0;
		while (top < 63 && !((solid >> top) & 1))
			top++;
		uint32_t cell = static_cast<uint32_t>(top) << 26;
		if (solid != (~0ULL << top))
			cell |= Complex;
		cell |= ShownColor(map.GetColor(x, y, top));
		cells[IndexX(x) + IndexY(y)] = cell;
		if (top < highestZ)
			highestZ = top;
	}
} // namespace ps2
