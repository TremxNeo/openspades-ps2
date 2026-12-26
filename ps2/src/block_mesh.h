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
		enum { Size = 16, PerSide = 512 / Size, BandSize = 4 };

		/**
		 * Closer than this, a face can be partly behind the eye or too far beside the picture
		 * for the GS, and still be in view. `WorldView` cuts those to size, block by block, so
		 * they have to be single there.
		 */
		static constexpr float DetailDistance = 12.f;
		enum {
			NoDetail = -1000,
			/** How far it reaches up and down, and how far the eye can go from there. */
			DetailHeight = 18,
			DetailSlack = 5
		};
		static_assert(DetailHeight - DetailSlack > DetailDistance, "faces would be missing");

		/**
		 * With a longer view than the usual one, what is further away than this consists of
		 * blocks that are twice as wide. So there are about as many faces as without it.
		 */
		static constexpr float CoarseDistance = 100.f, UsualRadius = 128.f;

		struct Chunk {
			/** Null if it has not been made yet. */
			BlockFace *faces = nullptr;
			/** Around this height all faces are single ones; `NoDetail` if nowhere. */
			int16_t detail = NoDetail;
			/** The last frame in which someone asked for it. */
			uint32_t lastUse = 0;
			/** Each side starts at a multiple of 16 bytes. */
			uint32_t first[NumBlockSides];
			uint16_t count[NumBlockSides] = {};
			/**
			 * The faces of a side are sorted by how high they start, in steps of `BandSize`
			 * blocks. This is how many there are above each step, always an even number.
			 */
			uint16_t above[NumBlockSides][64 / BandSize];
			/** z of its highest block. */
			uint8_t top;
			bool outdated = false;
			/** Whether its blocks are twice as wide. */
			bool coarse = false;
			uint32_t bytes;
		};

		BlockMesh(const spades::client::GameMap &map, SurfaceMap &surface);
		~BlockMesh();
		BlockMesh(const BlockMesh &) = delete;
		void operator=(const BlockMesh &) = delete;

		/**
		 * The light on the faces. If it has changed, all of them are made again, but not at
		 * once: a server can do that all the time.
		 */
		void SetAtmosphere(const Atmosphere &atmosphere);

		/**
		 * Chunk coordinates can be anything, because the map repeats itself beyond its
		 * edges, as on the desktop. If the memory is full, chunks that have not been
		 * made yet are empty.
		 */
		const Chunk &Get(int cx, int cy) {
			cx &= PerSide - 1;
			cy &= PerSide - 1;
			Chunk &chunk = chunks[cy * PerSide + cx];
			chunk.lastUse = frame;
			// what is forgotten now is still in memory for a while
			constexpr uint32_t MostRetired = 256 << 10;
			if (!chunk.faces && (totalBytes < mostBytes || (retiredBytes < MostRetired && Forget(-1))))
				Make(cx, cy);
			return chunk;
		}

		/**
		 * Has to come once per frame, first. Makes a few chunks around the eye that are
		 * new or outdated, up to `radius` blocks away, and forgets the furthest ones if
		 * there are too many.
		 */
		void Update(spades::Vector3 eye, float radius);

		/** How often a chunk was made. */
		uint32_t GetNumMade() const { return numMade; }

		/** Calls `fn(z, side, color)` for the faces of a column, `mask` limits the blocks. */
		template <class Fn> void ForEachFace(int x, int y, uint64_t mask, Fn fn) const;

		/** Chunk offsets around the eye, the nearest first. */
		struct Offset {
			int8_t x, y;
		};
		const std::vector<Offset> &GetOffsets() const { return offsets; }
		/** No block of the map is above this z. */
		int GetHighestZ() const { return surface.HighestZ(); }
		const SurfaceMap &GetSurface() const { return surface; }

	private:
		enum {
			FramesInUse = 3,
			/** What was in view a moment ago will soon be again. */
			FramesToKeep = 60
		};
		struct Retired {
			BlockFace *faces;
			uint32_t bytes;
			int framesLeft;
		};

		const spades::client::GameMap &map;
		SurfaceMap &surface;
		const Atmosphere *air = nullptr;
		/** What the faces were made with. */
		Atmosphere::Lights lights = {};
		Chunk chunks[PerSide * PerSide];
		std::vector<Offset> offsets;
		/** The GS may still be reading these. */
		std::vector<Retired> retired;
		std::vector<BlockFace> lists[NumBlockSides];
		/** For `Make`: the last face at each place that one more block could go on with. */
		uint16_t open[NumBlockSides][Size][64], openRow[2][64];
		spades::Vector3 eye;
		/** Whether there can be coarse chunks. */
		bool isLong = false;
		uint32_t frame = 0, numMade = 0;
		uint32_t totalBytes = 0, retiredBytes = 0;
		/**
		 * True if there was nothing to do for any chunk around the one at (`settledX`,
		 * `settledY`), and nothing has changed since then.
		 */
		bool settled = false;
		int settledX = 0, settledY = 0, settledReach = 0;
		/** How large all chunks together may be, and what is made without need. */
		uint32_t mostBytes = 0, usualBytes = 0;

		/** The way from the eye to a chunk along the ground, 0 inside of it. */
		float GetDistance(int cx, int cy) const;
		/** Whether the faces around the eye are single ones where they have to be. */
		bool HasDetail(const Chunk &chunk, float distance, float slack) const;
		/**
		 * Makes room: throws away the furthest chunk that nobody has asked for lately, if it
		 * is further away than `distance`.
		 */
		bool Forget(int distance);

		/** If it is wrong for the distance. What is only a little wrong can stay. */
		bool HasWrongSize(const Chunk &chunk, float distance) const {
			return isLong && distance > CoarseDistance + (chunk.coarse ? 0.f : 12.f) ? !chunk.coarse
			                                                                         : chunk.coarse;
		}

		void Make(int cx, int cy);
		/** The same faces for `Store`, but of blocks that are twice as wide. */
		void MakeCoarse(int cx, int cy);
		/** What `ForEachFace` says for one face. */
		uint32_t GetColor(int x, int y, int z, BlockSide side) const;
		void JoinColumn(BlockSide side, std::size_t begin, int detail);
		void JoinRow(BlockSide side, std::size_t begin, int detail);
		void Store(Chunk &chunk);
		void Retire(Chunk &chunk);
	};

	template <class Fn>
	void BlockMesh::ForEachFace(int x, int y, uint64_t mask, Fn fn) const {
		x &= 511;
		y &= 511;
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
			const uint64_t neighbour = map.GetSolidMapWrapped(x + s.x, y + s.y);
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
