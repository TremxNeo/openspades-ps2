// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <Client/Player.h>
#include <Client/World.h>

#include "gfx.h"
#include "settings.h"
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
			/** The right stick chooses a colour at the moment. */
			bool choosingColor = false;
			/** Seconds until a dead player comes back, and the gun they get then. */
			float respawnTime = 0.f;
			const char *nextGun = "";
			float aimDownState = 0.f;
			int framesPerSecond = 0;
			/** For the controls page: milliseconds per frame, and samples per pixel. */
			float gameTime = 0.f, drawTime = 0.f;
			int samples = 1;
			bool padConnected = true;
			bool showSpeed = true;
			/** The picture is shown on a 16:9 screen. */
			bool wide = false;
			Settings::SmallMap smallMap = Settings::SmallMap::Near;
			bool showHelp = false;
		};

		explicit Hud(const SurfaceMap &surface);

		void Clear();
		/** Sends pictures to the graphics chip again, after it lost them. */
		void RefreshPictures() { minimapX = -1000; }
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
		int minimapX = -1000, minimapY = -1000, minimapStep = 1;
		float minimapAge = 0.f;

		void DrawHurtFlash(Gfx &gfx, spades::client::Player &player);
		void DrawHurtRing(Gfx &gfx, spades::client::Player &player);
		/** Returns what else there is to say about it, or null. */
		const char *DrawAmmo(Gfx &gfx, spades::client::Player &player);
		void DrawPalette(Gfx &gfx, int selected, bool choosing);
		/** Every pixel is `step` blocks wide. */
		void DrawMinimap(Gfx &gfx, spades::client::World &world, spades::client::Player &player,
		                 int step);
		void DrawAlert(Gfx &gfx);
		void DrawHelp(Gfx &gfx, const State &state);
	};

	/**
	 * Marks where the player is and looks, and the rest of the team. The block `x0`,
	 * `y0` of the map is at `left`, `top`, and a block is `scaleX` by `scaleY` big.
	 */
	void DrawMapPlayers(Gfx &gfx, spades::client::World &world, spades::client::Player &player,
	                    float x0, float y0, float left, float top, float scaleX, float scaleY,
	                    float width, float height);

	/** Draws a line of text with its shadow and returns its width. */
	float DrawText(Gfx &gfx, float x, float y, const char *text, uint32_t color);
	float TextWidth(const char *text);
} // namespace ps2
