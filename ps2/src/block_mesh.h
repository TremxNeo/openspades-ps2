// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <vector>

#include <Client/GameMap.h>

#include "atmosphere.h"
#include "bits.h"
#include "gfx.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * The faces of the map's blocks that something could see, in chunks of 16x16
	 * columns. Like `GLMapRenderer`'s chunks, each is made when it is needed, and again
	 * when blocks or the light on them change.
	 */
	class BlockMesh {
	public:
		/** Columns along a chunk, and chunks along the map. */
		enum { Size = 16, PerSide = 512 / Size };

		struct Chunk {
			/** Null if it has not been made yet. */
			BlockFace *faces = nullptr;
			/** Each side starts at a multiple of 16 bytes. */
			uint32_t first[NumBlockSides];
			uint16_t count[NumBlockSides] = {};
			/** z of its highest block. */
			uint8_t top;
			bool outdated;
			uint32_t bytes;
		};

		BlockMesh(const spades::client::GameMap &map, SurfaceMap &surface);
		~BlockMesh();
		BlockMesh(const BlockMesh &) = delete;
		void operator=(const BlockMesh &) = delete;

		/** The light on the faces, which are all made again if it changed. */
		void SetAtmosphere(const Atmosphere &atmosphere) {
			air = &atmosphere;
			Clear();
		}

		/**
		 * Chunk coordinates are 0 to `PerSide` - 1. If the memory is full, chunks
		 * that have not been made yet are empty.
		 */
		const Chunk &Get(int cx, int cy) {
			Chunk &chunk = chunks[cy * PerSide + cx];
			if (!chunk.faces && totalBytes < mostBytes)
				Make(cx, cy);
			return chunk;
		}
		/** A piece of the sea around the map. */
		const Chunk &GetSea() const { return sea; }

		/**
		 * Has to come once per frame, first. Makes a few chunks around the eye that are
		 * new or outdated, up to `radius` blocks away, and forgets the furthest ones if
		 * there are too many.
		 */
		void Update(float eyeX, float eyeY, float radius);

		/** Calls `fn(z, side, color)` for the faces of a column, `mask` limits the blocks. */
		template <class Fn> void ForEachFace(int x, int y, uint64_t mask, Fn fn) const;

		/** Chunk offsets around the eye, the nearest first. */
		struct Offset {
			int8_t x, y;
		};
		const std::vector<Offset> &GetOffsets() const { return offsets; }

	private:
		enum { FramesInUse = 3 };
		struct Retired {
			BlockFace *faces;
			int framesLeft;
		};

		const spades::client::GameMap &map;
		SurfaceMap &surface;
		const Atmosphere *air = nullptr;
		Chunk chunks[PerSide * PerSide];
		Chunk sea;
		std::vector<Offset> offsets;
		/** The GS may still be reading these. */
		std::vector<Retired> retired;
		std::vector<BlockFace> lists[NumBlockSides];
		uint32_t totalBytes = 0;
		/** How large all chunks together may be, and what is made without need. */
		uint32_t mostBytes = 0, usualBytes = 0;

		void Clear();
		void Make(int cx, int cy);
		void Store(Chunk &chunk);
		void Retire(Chunk &chunk);
		/** The solid blocks of a column. Beyond the map there is only water. */
		uint64_t SolidAt(int x, int y) const {
			return ((x | y) & ~511) ? 1ULL << 63 : map.GetSolidMapWrapped(x, y);
		}
	};

	template <class Fn>
	void BlockMesh::ForEachFace(int x, int y, uint64_t mask, Fn fn) const {
		if ((x | y) & ~511)
			return;
		const uint32_t cell = surface.At(x, y);
		const int top = SurfaceMap::Top(cell);
		const uint64_t solid = map.GetSolidMapWrapped(x, y), wanted = solid & mask;
		const bool shaded = (cell & SurfaceMap::Shaded) != 0;
		auto raw = [&](int z) { return SurfaceMap::ShownColor(map.GetColor(x, y, z)); };
		auto color = [&](int z) { return z == top ? cell & SurfaceMap::ColorMask : raw(z); };

		// tops
		uint64_t faces = wanted & ~(solid << 1);
		for (; faces; faces &= faces - 1) {
			const int z = CountTrailingZeros(faces);
			const Atmosphere::Level level =
			  z == top ? (shaded ? Atmosphere::ShadedTop : Atmosphere::Top)
			           : (surface.IsSunny(x, y, z) ? Atmosphere::Top : Atmosphere::Foot);
			fn(z, z == 63 ? BlockSide::Water : BlockSide::Top, air->Light(color(z), level));
		}
		// ceilings
		faces = wanted & ~(solid >> 1) & ~(1ULL << 63);
		for (; faces; faces &= faces - 1) {
			const int z = CountTrailingZeros(faces);
			fn(z, BlockSide::Bottom, air->Light(raw(z), Atmosphere::Ceiling));
		}
		// sides
		static const struct {
			BlockSide side;
			int x, y;
		} sides[4] = {{BlockSide::West, -1, 0},
		              {BlockSide::East, 1, 0},
		              {BlockSide::North, 0, -1},
		              {BlockSide::South, 0, 1}};
		for (const auto &s : sides) {
			const uint64_t neighbour = SolidAt(x + s.x, y + s.y);
			// the sun shines from the north
			const bool facesSun = s.side == BlockSide::North;
			for (faces = wanted & ~neighbour; faces; faces &= faces - 1) {
				const int z = CountTrailingZeros(faces);
				Atmosphere::Level level;
				if (z == top)
					// this colour already has the light of the top in it
					level = shaded ? Atmosphere::ShadedSide
					               : (facesSun ? Atmosphere::SunnySide : Atmosphere::Side);
				else if (facesSun && surface.IsSunny(x, y, z))
					level = Atmosphere::SunnySide;
				else
					level = ((neighbour >> z) >> 1) & 1 ? Atmosphere::Foot : Atmosphere::Side;
				fn(z, s.side, air->Light(color(z), level));
			}
		}
	}
} // namespace ps2
