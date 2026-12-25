// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "tint.h"

using spades::client::GameMap;

namespace ps2 {
	void TintGreyMap(GameMap &map) {
		for (int y = 0; y < map.Height(); y++)
			for (int x = 0; x < map.Width(); x++) {
				const uint64_t solid = map.GetSolidMapWrapped(x, y);
				const uint64_t buried = map.GetSolidMapWrapped(x - 1, y) &
				                        map.GetSolidMapWrapped(x + 1, y) &
				                        map.GetSolidMapWrapped(x, y - 1) &
				                        map.GetSolidMapWrapped(x, y + 1) & (solid << 1) &
				                        ((solid >> 1) | (1ULL << 63));
				uint64_t open = solid & ~buried;
				if (open & (1ULL << 62))
					open &= ~(1ULL << 63); // the bottom layer is only visible as water
				for (int z = 0; open; z++, open >>= 1) {
					if (!(open & 1))
						continue;
					const uint32_t old = map.GetColor(x, y, z);
					const int light =
					  ((old & 0xff) + ((old >> 8) & 0xff) + ((old >> 16) & 0xff)) / 3;
					int r, g, b;
					if (z == 63) { r = 45; g = 100; b = 165; }      // water
					else if (z >= 61) { r = 180; g = 160; b = 105; } // shore
					else if (z >= 46) { r = 90; g = 145; b = 55; }   // grass
					else if (z >= 33) { r = 70; g = 115; b = 50; }   // upland
					else if (z >= 26) { r = 135; g = 115; b = 90; }  // rock
					else { r = 220; g = 228; b = 235; }              // snow
					r = r * (light + 40) / 140;
					g = g * (light + 40) / 140;
					b = b * (light + 40) / 140;
					if (r > 255) r = 255;
					if (g > 255) g = 255;
					if (b > 255) b = 255;
					map.Set(x, y, z, true, (old & 0xff000000U) | (b << 16) | (g << 8) | r, true);
				}
			}
	}
} // namespace ps2
