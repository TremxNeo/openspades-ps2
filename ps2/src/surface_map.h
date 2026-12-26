// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <bitset>
#include <cstdint>
#include <functional>
#include <vector>

#include <Client/GameMap.h>
#include <Client/IGameMapListener.h>
#include <Core/Math.h>

namespace ps2 {
	class Flashes;
	class Flashlights;

	/**
	 * One word per map column: how high it is and the colour of its top block.
	 *
	 * This is all that is needed for most columns. They are stored in 4x4 tiles: a
	 * tile is one 64-byte line of the EE's data cache, which has only 8 KiB. Reading
	 * `GameMap` directly misses the cache on almost every step.
	 *
	 * The colours can have sunlight, shadows and corner shading in them. That is
	 * only worked out again where blocks change.
	 */
	class SurfaceMap : public spades::client::IGameMapListener {
	public:
		enum : uint32_t {
			/** The sun does not reach the top block. */
			Shaded = 1U << 24,
			/** The column has gaps below its top block; ask `GameMap` for the details. */
			Complex = 1U << 25,
			ColorMask = 0x00ffffffU,
			/** Which bits of a cell index come from x, and which from y. */
			MaskX = 0x3f80cU,
			MaskY = 0x007f3U,
		};

		SurfaceMap(spades::client::GameMap &map, spades::IntVector3 fogColor);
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
		/**
		 * z of the highest block of a column that has no gaps below it. Nobody can look
		 * through what is from there on down. The index is `GroundX` + `GroundY`: a cache
		 * line has 8x8 columns, and the lines are placed so that those along any way over the
		 * map fit into the cache together.
		 */
		const uint8_t *Ground() const { return ground; }
		static inline uint32_t GroundX(int x) {
			return (static_cast<uint32_t>(x) & 7U) | ((static_cast<uint32_t>(x) & 0x1f8U) << 3);
		}
		static inline uint32_t GroundY(int y) {
			const uint32_t line = static_cast<uint32_t>(y) & 0x1f8U;
			return ((static_cast<uint32_t>(y) & 7U) << 3) + (line << 9) + (line << 5);
		}
		/** No block anywhere on the map is above this z. */
		int HighestZ() const { return highestZ; }

		/** What a block's health does to its colour: damaged blocks are darker. */
		static inline uint32_t ShownColor(uint32_t color) {
			if ((color >> 24) < 100)
				return (color >> 1) & 0x007f7f7fU;
			return color & ColorMask;
		}

		/** `fn(x, y)` hears of columns that may look different now. */
		void SetListener(std::function<void(int, int)> fn) { listener = std::move(fn); }

		/** Goes over the whole map, which takes about a second. Tells no listener. */
		void SetSunlight(bool on) { SetLight(on ? Light::Sun : Light::Plain); }
		/** At night, only corners are darker, for the flashlight. */
		enum class Light : uint8_t { Plain, Sun, Night };
		void SetLight(Light l);
		bool IsNight() const { return kind == Light::Night; }
		/** Whether the sun reaches a place. It does everywhere without `SetSunlight`. */
		inline bool IsSunny(int x, int y, int z) const { return GetSunEnd(x, y - z) >= z; }
		/**
		 * z of the first block whose top is hit by the sun ray that comes through the tops at
		 * `x` and y - z = `ray`. 64 without `SetSunlight`.
		 */
		inline int GetSunEnd(int x, int ray) const {
			return sunEnd[((x & 511) << 9) + (ray & 511)];
		}
		/** What is left of the light on the ground without sun. */
		spades::Vector3 GetShade() const { return shade; }
		/**
		 * Light at any place, for each colour. Next to an explosion, it can be more than 1. At
		 * night, it is always 1, because that comes later: see `Gfx::Darken`.
		 */
		spades::Vector3 LightAt(spades::Vector3 position) const;
		/**
		 * For the night: what flashes and flashlights make of the light at a place. That is for
		 * colours as they are shown, and at most 1.
		 * @param own is whether one's own counts, which `Gfx::Darken` knows about.
		 */
		spades::Vector3 LampsAt(spades::Vector3 position, bool own = false) const;
		/** `Flashlights::CloseLight` */
		spades::Vector3 CloseLight() const;
		/** They shine on what is there, but not on the colours in here. */
		void SetLamps(const Flashes *f, const Flashlights *l) {
			flashes = f;
			flashlights = l;
		}
		/** True if no block is between the two points. */
		bool IsVisible(spades::Vector3 eye, spades::Vector3 point) const;
		/** Finishes the corner shading around changed blocks, some of it each time. */
		void Update();

		void GameMapChanged(int x, int y, int z, spades::client::GameMap *) override;

	private:
		enum { SkySteps = 16 };

		spades::client::GameMap &map;
		int highestZ;
		Light kind = Light::Plain;
		const Flashes *flashes = nullptr;
		const Flashlights *flashlights = nullptr;
		std::function<void(int, int)> listener;

		/**
		 * Sun rays go one block down for each block towards +y. This is the z where
		 * each of them ends, by x and by the y where it comes in (64 if it does not).
		 * The same as `GLMapShadowRenderer`'s texture.
		 */
		uint8_t sunEnd[512 * 512];
		/** Light on a top without and with sun, by how much of the sky it sees. */
		uint8_t light[2][SkySteps + 1][3];
		spades::Vector3 shade;
		/** By distance and height of a wall, how much of the sky it hides (of 32). */
		uint8_t hidden[3][16];

		/** Columns whose neighbours need new corner shading. */
		std::vector<uint32_t> changed;
		std::bitset<512 * 512> isChanged;

		uint32_t cells[512 * 512] __attribute__((aligned(64)));
		uint8_t ground[512 * 512 + 64 * 256] __attribute__((aligned(64)));

		void ReadColumn(int x, int y);
		void TraceSun(int x, int start, int z);
		void Shade(int x, int y);
	};
} // namespace ps2
