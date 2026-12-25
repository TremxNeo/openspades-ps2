// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include <chrono>

#include <platform.h>

#include "check.h"

double ps2::GetSeconds() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
	  .count();
}

std::size_t check::freeMemory = 16 << 20;

std::size_t ps2::GetFreeMemory() { return check::freeMemory; }
