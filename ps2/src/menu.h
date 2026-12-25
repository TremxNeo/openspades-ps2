// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "controls.h"
#include "gfx.h"
#include "settings.h"

namespace ps2 {
	/** What the START button opens: two pages of settings, and respawning. */
	class Menu {
	public:
		enum class Action { None, Respawn };

		bool IsOpen() const { return open; }

		/** `repeated` are d-pad buttons as `Controls::Repeat` returns them. */
		Action Update(float dt, uint32_t pressed, uint32_t repeated, Settings &settings);
		void Draw(Gfx &gfx, const Settings &settings) const;

	private:
		bool open = false;
		int page = 0, selected = 0;
		/**
		 * Seconds left to say that the new video mode shows a picture. After that
		 * the old one comes back, because the TV may not support the new one.
		 */
		float confirmTime = 0.f;
		Settings::Video previousVideo = Settings::Video::Progressive480;
	};
} // namespace ps2
