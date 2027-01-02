// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Text, and what all menus have in common.
#pragma once

#include <cstdint>
#include <string>

#include "controls.h"
#include "gfx.h"

namespace ps2 {
	/**
	 * Draws a line of text (UTF-8) and returns its width. The buttons of button_icons.h may be
	 * in it. They keep their own colours, and only a black text makes them black, as a shadow.
	 */
	float DrawText(Gfx &gfx, float x, float y, const char *text, uint32_t color);
	float TextWidth(const char *text);
	void DrawTextCentered(Gfx &gfx, float centerX, float y, const char *text, uint32_t color);
	void DrawTextRight(Gfx &gfx, float right, float y, const char *text, uint32_t color);
	/** Cuts off what would be wider than `width`. */
	std::string FitText(const std::string &text, float width);
	/**
	 * The font has the letters of Western Europe. Others become "?". Buttons stay.
	 * A text that went through here does not change if it does so again.
	 */
	std::string PlainText(const std::string &text);

	namespace colors {
		constexpr uint32_t White = RGBA(128, 128, 128), Yellow = RGBA(128, 128, 64),
		                   Grey = RGBA(80, 80, 80), Red = RGBA(128, 48, 48);
		/** Behind menus, and behind the selected line of one. */
		constexpr uint32_t Panel = RGBA(0, 0, 0, 100), Selected = RGBA(128, 128, 128, 28);
	} // namespace colors

	/** What menus take from the controller. The left stick works like the d-pad there. */
	class MenuInput {
	public:
		struct Buttons {
			/** Pressed since the last time. */
			uint32_t pressed = 0;
			/** The directions and SQUARE (delete), again and again while they are held. */
			uint32_t repeated = 0;
		};
		/** Has to be called all the time, or held buttons would count as new ones. */
		Buttons Update(float dt, const PadState &pad);

	private:
		uint32_t previous = ~0U;
		float repeatTime = 0.f;
	};
} // namespace ps2
