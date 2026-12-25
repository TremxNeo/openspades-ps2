// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include <chrono>

#include <platform.h>

double ps2::GetSeconds() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
	  .count();
}
