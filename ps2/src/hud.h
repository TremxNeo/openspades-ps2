// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <Client/Player.h>
#include <Client/World.h>

#include "gfx.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * The on-screen display: `client::Client`'s in-game HUD (`Client_Draw.cpp`,
	 * `MapView.cpp`, `PaletteView.cpp`, `HurtRingView.cpp`), laid out for a TV.
	 */
	class Hud {
	public:
		enum class AlertType { Notice, Warning, Error };

		struct State {
			/** Selected colour, or -1 if the held colour was picked from the map. */
			int paletteIndex = 0;
			float aimDownState = 0.f;
			int framesPerSecond = 0;
			/** For the controls page: lines in the world picture and milliseconds per frame. */
			int detail = 0;
			float frameTime = 0.f;
			bool padConnected = true;
			bool showHelp = false;
		};

		explicit Hud(const SurfaceMap &surface);

		void Clear();
		void Update(float dt);

		void ShowAlert(const std::string &text, AlertType type, float seconds = 1.5f);
		/** `direction` points at whatever hurt the player. */
		void AddHurt(spades::Vector3 direction);

		void Draw(Gfx &gfx, spades::client::World &world, spades::client::Player &player,
		          const State &state);

		/** The desktop palette: 8 hues with 8 shades each. */
		static spades::IntVector3 PaletteColor(int index);

	private:
		struct HurtItem {
			spades::Vector3 direction;
			float fade;
		};

		const SurfaceMap &surface;
		float time = 0.f;
		std::string alert;
		AlertType alertType = AlertType::Notice;
		float alertAppearTime = -10.f, alertDisappearTime = -10.f;
		float hurtTime = -10.f;
		std::vector<HurtItem> hurtItems;

		uint16_t minimap[MinimapSize * MinimapSize] __attribute__((aligned(64)));
		int minimapX = -1000, minimapY = -1000;
		float minimapAge = 0.f;

		void DrawHurt(Gfx &gfx, spades::client::Player &player);
		void DrawAmmo(Gfx &gfx, spades::client::Player &player);
		void DrawPalette(Gfx &gfx, int selected);
		void DrawMinimap(Gfx &gfx, spades::client::World &world, spades::client::Player &player);
		void DrawAlert(Gfx &gfx);
		void DrawHelp(Gfx &gfx, const State &state);
	};

	/** Draws a line of text with its shadow and returns its width. */
	float DrawText(Gfx &gfx, float x, float y, const char *text, uint32_t color);
	float TextWidth(const char *text);
} // namespace ps2
