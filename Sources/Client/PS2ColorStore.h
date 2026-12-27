/*
 This file is part of OpenSpades.

 OpenSpades is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 OpenSpades is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with OpenSpades.  If not, see <http://www.gnu.org/licenses/>.

 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace spades {
	namespace client {
		/**
		 * Voxel colours for machines that can't hold the desktop `colorMap`
		 * (512 x 512 x 64 x 4 bytes = 64 MiB; the PS2 has 32 MiB in total).
		 *
		 * Only voxels that have been given a colour take up space. A VOXLAP map
		 * stores colours for surface voxels only, so this is a few MiB. A voxel
		 * without a stored colour reads as speckled dirt, like the desktop build.
		 */
		class PS2ColorStore {
			enum { Width = 512, Height = 512 };

			/** Bit `z` is set if voxel `z` of the column has a stored colour. */
			uint64_t mask[Width][Height];
			/** Where each column's colours start in `pool`, in ascending `z` order. */
			uint32_t offset[Width][Height];
			/** Number of `pool` slots reserved for each column. */
			uint8_t capacity[Width][Height];
			/**
			 * The pool, in pieces: one that has to move as it grows would need twice
			 * the memory for that moment. No column crosses from one into another.
			 */
			enum : uint32_t { PieceBits = 16, PieceSize = 1U << PieceBits };
			std::vector<std::unique_ptr<uint32_t[]>> pieces;
			uint32_t poolSize = 0;

			inline uint32_t *At(uint32_t position) const {
				return pieces[position >> PieceBits].get() + (position & (PieceSize - 1));
			}
			/** Room for `count` colours, right behind the last ones if that is possible. */
			uint32_t Allocate(uint32_t count) {
				if ((poolSize & (PieceSize - 1)) + count > PieceSize)
					poolSize = (poolSize + PieceSize - 1) & ~(PieceSize - 1);
				const uint32_t position = poolSize;
				poolSize += count;
				while (pieces.size() * PieceSize < poolSize)
					pieces.emplace_back(new uint32_t[PieceSize]);
				return position;
			}

			// two 32-bit halves: the EE has no 64-bit multiply
			static inline int CountBits32(uint32_t v) {
				v = v - ((v >> 1) & 0x55555555U);
				v = (v & 0x33333333U) + ((v >> 2) & 0x33333333U);
				v = (v + (v >> 4)) & 0x0f0f0f0fU;
				return static_cast<int>((v * 0x01010101U) >> 24);
			}
			static inline int CountBits(uint64_t v) {
				return CountBits32(static_cast<uint32_t>(v)) +
				       CountBits32(static_cast<uint32_t>(v >> 32));
			}

		public:
			PS2ColorStore() : mask{}, offset{}, capacity{} {}
			PS2ColorStore(const PS2ColorStore &) = delete;
			void operator=(const PS2ColorStore &) = delete;

			static inline uint32_t DirtColor(int x, int y, int z) {
				uint32_t h = static_cast<uint32_t>(x) * 73856093U ^
				             static_cast<uint32_t>(y) * 19349663U ^
				             static_cast<uint32_t>(z) * 83492791U;
				h ^= h >> 13;
				return (0x00284067U ^ (h & 0x070707U)) | (100U << 24);
			}

			inline uint32_t Get(int x, int y, int z) const {
				uint64_t m = mask[x][y];
				uint64_t bit = 1ULL << z;
				if (!(m & bit))
					return DirtColor(x, y, z);
				uint64_t below = m & (bit - 1);
				// the top voxel of a column is the common case
				return At(offset[x][y])[below ? CountBits(below) : 0];
			}

			/** Room for a colour at each bit of `voxels`, in a column that has none yet. */
			void Reserve(int x, int y, uint64_t voxels) {
				if (!voxels)
					return;
				const int count = CountBits(voxels);
				const uint32_t position = Allocate(count);
				std::fill_n(At(position), count, 0U);
				offset[x][y] = position;
				capacity[x][y] = static_cast<uint8_t>(count);
				mask[x][y] = voxels;
			}

			void Set(int x, int y, int z, uint32_t color) {
				uint64_t m = mask[x][y];
				uint64_t bit = 1ULL << z;
				int index = CountBits(m & (bit - 1));
				if (m & bit) {
					At(offset[x][y])[index] = color;
					return;
				}

				int count = CountBits(m);
				if (count >= capacity[x][y]) {
					// Move the column to the end of the pool. The old slots are
					// left behind; this only happens when a new block is exposed
					// or built.
					int newCapacity = count == 0 ? 1 : count + 4;
					if (newCapacity > 64)
						newCapacity = 64;
					const uint32_t oldOffset = offset[x][y];
					const uint32_t used = oldOffset & (PieceSize - 1);
					if (oldOffset + capacity[x][y] == poolSize && capacity[x][y] > 0 &&
					    used + newCapacity <= PieceSize) {
						// already the last column in the pool: grow in place
						poolSize = oldOffset + newCapacity;
					} else {
						const uint32_t newOffset = Allocate(newCapacity);
						for (int i = 0; i < count; i++)
							At(newOffset)[i] = At(oldOffset)[i];
						offset[x][y] = newOffset;
					}
					capacity[x][y] = static_cast<uint8_t>(newCapacity);
				}

				uint32_t *column = At(offset[x][y]);
				for (int i = count; i > index; i--)
					column[i] = column[i - 1];
				column[index] = color;
				mask[x][y] = m | bit;
			}
		};
	} // namespace client
} // namespace spades
