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

#include <cstddef>
#include <cstdint>
#include <vector>

namespace spades {
	namespace client {
		/**
		 * Blocks with a number each. `std::unordered_map` allocates memory for every block,
		 * which takes longer than anything else when a large building collapses.
		 */
		class PS2BlockTable {
			struct Entry {
				uint32_t block;
				int number;
			};
			enum : uint32_t { Nothing = 0xffffffffU };

			/** The length is a power of 2. */
			std::vector<Entry> entries;
			std::size_t count = 0;

			Entry &Find(uint32_t block) {
				const std::size_t mask = entries.size() - 1;
				std::size_t i = (block * 2654435761U >> 8) & mask;
				while (entries[i].block != block && entries[i].block != Nothing)
					i = (i + 1) & mask;
				return entries[i];
			}

		public:
			explicit PS2BlockTable(std::size_t expected = 300) {
				std::size_t size = 64;
				while (size * 2 < expected * 3)
					size *= 2;
				entries.assign(size, Entry{Nothing, -1});
			}

			static uint32_t Pack(int x, int y, int z) {
				return static_cast<uint32_t>(x) | static_cast<uint32_t>(y) << 9 |
				       static_cast<uint32_t>(z) << 18;
			}

			/** The block's number, or -1. */
			int Get(uint32_t block) { return Find(block).number; }

			/** Adds the block, unless it is there already. Returns the number it had, or -1. */
			int Add(uint32_t block, int number) {
				Entry &entry = Find(block);
				if (entry.block == block)
					return entry.number;
				entry = Entry{block, number};
				if (++count * 3 > entries.size() * 2) {
					std::vector<Entry> old(entries.size() * 2, Entry{Nothing, -1});
					old.swap(entries);
					for (const Entry &e : old)
						if (e.block != Nothing)
							Find(e.block) = e;
				}
				return -1;
			}
		};
	} // namespace client
} // namespace spades
