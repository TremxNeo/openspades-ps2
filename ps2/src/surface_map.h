// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include <Client/GameMap.h>
#include <Client/IGameMapListener.h>

namespace ps2 {
	/**
	 * One word per map column: how high it is and the colour of its top block.
	 *
	 * This is all the renderer needs for most columns. It walks tens of thousands
	 * of them per frame, and the EE's data cache is only 8 KiB, so the columns are
	 * stored in 4x4 tiles: a tile is one 64-byte cache line, whichever way the
	 * walk goes. Reading `GameMap` directly misses the cache on almost every step.
	 */
	class SurfaceMap : public spades::client::IGameMapListener {
	public:
		enum : uint32_t {
			/** The column has gaps below its top block; ask `GameMap` for the details. */
			Complex = 1U << 25,
			ColorMask = 0x00ffffffU,
			/** Which bits of a cell index come from x, and which from y. */
			MaskX = 0x3f80cU,
			MaskY = 0x007f3U,
		};

		explicit SurfaceMap(spades::client::GameMap &map);
		~SurfaceMap();
		SurfaceMap(const SurfaceMap &) = delete;
		void operator=(const SurfaceMap &) = delete;

		static inline uint32_t IndexX(int x) {
			return ((static_cast<uint32_t>(x) & 3U) << 2) |
			       ((static_cast<uint32_t>(x) & 0x1fcU) << 9);
		}
		static inline uint32_t IndexY(int y) {
			return (static_cast<uint32_t>(y) & 3U) | ((static_cast<uint32_t>(y) & 0x1fcU) << 2);
		}
		static inline int XOf(uint32_t index) {
			return static_cast<int>(((index >> 2) & 3U) | ((index >> 9) & 0x1fcU));
		}
		static inline int YOf(uint32_t index) {
			return static_cast<int>((index & 3U) | ((index >> 2) & 0x1fcU));
		}

		/** z of the top block of a column (0..63, smaller is higher). */
		static inline int Top(uint32_t cell) { return static_cast<int>(cell >> 26); }

		const uint32_t *Cells() const { return cells; }
		uint32_t At(int x, int y) const { return cells[IndexX(x) + IndexY(y)]; }
		/** No block anywhere on the map is above this z. */
		int HighestZ() const { return highestZ; }
		/** Average colour of the map's water, for the sea around it. */
		uint32_t WaterColor() const { return waterColor; }

		/** What a block's health does to its colour: damaged blocks are darker. */
		static inline uint32_t ShownColor(uint32_t color) {
			if ((color >> 24) < 100)
				return (color >> 1) & 0x007f7f7fU;
			return color & ColorMask;
		}

		void GameMapChanged(int x, int y, int z, spades::client::GameMap *) override;

	private:
		spades::client::GameMap &map;
		int highestZ;
		uint32_t waterColor;
		uint32_t cells[512 * 512] __attribute__((aligned(64)));

		void Rebuild(int x, int y);
	};
} // namespace ps2
