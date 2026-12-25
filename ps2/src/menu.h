// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "settings.h"
#include "ui.h"

namespace ps2 {
	/** What the START button opens, and the settings of the main menu. */
	class Menu {
	public:
		enum class Context { Title, Offline, Online };
		enum class Action { None, Respawn, TeamAndGun, ButtonList, EditName, Save, Leave };

		explicit Menu(Context context) : context(context) {}

		bool IsOpen() const { return open; }
		void SetOpen(bool open);

		Action Update(float dt, const MenuInput::Buttons &buttons, Settings &settings);
		void Draw(Gfx &gfx, const Settings &settings) const;

	private:
		Context context;
		bool open = false;
		/** Into the pages for `context`, and into the lines of that page. */
		int page = 0, line = 0;
		/**
		 * Seconds left to say that the new video mode shows a picture. After that
		 * the old one comes back, because the TV may not support the new one.
		 */
		float confirmTime = 0.f;
		Settings::Video previousVideo = Settings::Video::Progressive480;

		int GetNumPages() const;
	};
} // namespace ps2
