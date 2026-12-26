// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "gfx.h"

namespace ps2 {
	/**
	 * What each button does, around a picture of the controller. It is made of rectangles,
	 * because there is no room for another picture in the video memory. Leaves the lines from
	 * `ControlsEnd` on to the caller.
	 */
	void DrawControls(Gfx &gfx, bool wide, bool online);
	constexpr float ControlsEnd = 378.f;
} // namespace ps2
