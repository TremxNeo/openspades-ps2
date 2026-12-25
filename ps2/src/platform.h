// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Small things that `main_ps2.cpp` and `host/` each do in their own way.
#pragma once

#include <cstddef>

namespace ps2 {
	/** Seconds since some time before the game was started. */
	double GetSeconds();

	/** How much more memory there is, in bytes. */
	std::size_t GetFreeMemory();
} // namespace ps2
