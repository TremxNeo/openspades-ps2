// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <string>

namespace ps2 {
	/**
	 * What a server says, for somebody without a keyboard: "Press [E] to open" becomes
	 * "Press", a picture of the button, "to open". The keys are those of the desktop version.
	 */
	std::string WithButtons(const std::string &text, bool holdsBlock);
} // namespace ps2
