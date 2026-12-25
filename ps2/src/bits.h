// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

namespace ps2 {
	/**
	 * The EE has no count-trailing-zeros instruction and `__builtin_ctz` calls into
	 * libgcc. The exponent of the lowest set bit as a float does it inline. `v` must
	 * not be zero.
	 */
	inline int CountTrailingZeros(uint64_t v) {
		uint32_t word = static_cast<uint32_t>(v);
		int base = 0;
		if (!word) {
			word = static_cast<uint32_t>(v >> 32);
			base = 32;
		}
		union {
			float f;
			uint32_t u;
		} lowest;
		lowest.f = static_cast<float>(static_cast<int32_t>(word & (0U - word)));
		return base + static_cast<int>((lowest.u >> 23) & 0xff) - 127;
	}
} // namespace ps2
