// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <functional>

namespace ps2 {
	/**
	 * `client::GameMapLoader` calls this now and then while it decodes a map, with
	 * how much of it is done (0 to 1). Decoding takes a few seconds.
	 */
	extern std::function<void(float)> onMapProgress;
} // namespace ps2
