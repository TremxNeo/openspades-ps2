// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/GameMap.h>

namespace ps2 {
	/**
	 * The bundled map is OpenSpades' title screen backdrop, painted in greys.
	 * Colour its surface by height and keep the painted light and shade.
	 */
	void TintGreyMap(spades::client::GameMap &map);
} // namespace ps2
