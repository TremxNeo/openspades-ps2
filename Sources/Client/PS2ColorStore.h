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

#include <cstdint>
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
			std::vector<uint32_t> pool;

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
			PS2ColorStore() : mask{}, offset{}, capacity{} { pool.reserve(768 * 1024); }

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
				return pool[offset[x][y] + (below ? CountBits(below) : 0)];
			}

			void Set(int x, int y, int z, uint32_t color) {
				uint64_t m = mask[x][y];
				uint64_t bit = 1ULL << z;
				int index = CountBits(m & (bit - 1));
				if (m & bit) {
					pool[offset[x][y] + index] = color;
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
					uint32_t newOffset = static_cast<uint32_t>(pool.size());
					if (offset[x][y] + capacity[x][y] == pool.size() && capacity[x][y] > 0) {
						// already the last column in the pool: grow in place
						newOffset = offset[x][y];
						pool.resize(newOffset + newCapacity);
					} else {
						pool.resize(newOffset + newCapacity);
						for (int i = 0; i < count; i++)
							pool[newOffset + i] = pool[offset[x][y] + i];
					}
					offset[x][y] = newOffset;
					capacity[x][y] = static_cast<uint8_t>(newCapacity);
				}

				uint32_t *column = &pool[offset[x][y]];
				for (int i = count; i > index; i--)
					column[i] = column[i - 1];
				column[index] = color;
				mask[x][y] = m | bit;
			}
		};
	} // namespace client
} // namespace spades
