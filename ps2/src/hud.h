// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <Client/Player.h>
#include <Client/World.h>

#include "gfx.h"
#include "map_tracers.h"
#include "settings.h"
#include "surface_map.h"

namespace ps2 {
	/** Something that a server wants on the map. */
	struct MapMark {
		spades::Vector3 position;
		spades::IntVector3 color;
		float opacity;
		/** Seconds since somebody has pointed at this place, or less than 0 for a player. */
		float age;
	};

	/** Whom a map is for. */
	struct MapViewpoint {
		spades::Vector3 position, front;
		spades::IntVector3 color;
		/** 2 and above sees everybody. */
		int team;
		/** Whose eyes these are, or -1. */
		int player;
		std::vector<MapMark> marks;
		/** They come on top of everything else, also of the names. */
		const MapTracers *tracers;
	};

	/**
	 * The on-screen display: `client::Client`'s in-game HUD (`Client_Draw.cpp`,
	 * `MapView.cpp`, `PaletteView.cpp`, `HurtRingView.cpp`), laid out for a TV. The items
	 * and the health bar are those of ZeroSpades.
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
			/** Other players: whom one aims at, and whom a spectator watches. */
			std::string aimedAt, watched;
			/** There is something else in the middle of the picture. */
			bool middleCovered = false;
			/** Another item is on its way into the player's hands, or the gun is reloaded. */
			bool showItems = false;
			/** Goes from 1 to 0 after a hit. */
			float hitMarker = 0.f;
			bool hitFriend = false;
			float aimDownState = 0.f;
			int framesPerSecond = 0;
			/** For the controls page: milliseconds per frame, and samples per pixel. */
			float gameTime = 0.f, drawTime = 0.f;
			int samples = 1;
			/** Also for that page: faces of the map, and parts made ready in a second. */
			int numFaces = 0, numMade = 0;
			/** Main memory that is left, in KiB. */
			int freeMemory = 0;
			bool padConnected = true;
			bool showSpeed = true;
			/** The picture is shown on a 16:9 screen. */
			bool wide = false;
			bool showHelp = false, online = false;
			/** Nobody wants to see any of it, for a picture or a video. */
			bool hidden = false;
			/** There is a compass at the top. */
			bool compass = false;
			/** Seconds since that changed. */
			float hiddenTime = 0.f;
			/** There is chat where alerts are otherwise. */
			bool chatShown = false;
			/** What is said at the start. */
			const char *hint = "";
		};

		explicit Hud(const SurfaceMap &surface);

		void Clear();
		/** Sends pictures to the graphics chip again, after it lost them. */
		void RefreshPictures() { minimapX = Nowhere; }
		void Update(float dt, Settings::SmallMap smallMap);

		void ShowAlert(const std::string &text, AlertType type, float seconds = 1.5f);
		/** It has been done, if it is still shown. */
		void HideAlert(const std::string &text);
		/** `direction` points at whatever hurt the player. */
		void AddHurt(spades::Vector3 direction);

		/** `player` is null for spectators. */
		void Draw(Gfx &gfx, spades::client::World &world, spades::client::Player *player,
		          const MapViewpoint &viewpoint, const State &state);

		/** What the kills are listed below, at the right. */
		float BelowMinimap() const;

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
		/** What the player had in the last picture, how much went with the last hit, and when. */
		int health = 100, damage = 0;
		float damageTime = -10.f;
		/** The item in the last picture, when it was chosen, and until when they are shown. */
		int item = -1;
		float itemTime = -10.f, itemsUntil = -10.f;

		uint16_t minimap[MinimapSize * MinimapSize] __attribute__((aligned(64)));
		enum { Nowhere = -10000 };
		/** Where its top left corner is, and the next row to look at again. */
		int minimapX = Nowhere, minimapY = Nowhere, minimapStep = 1, minimapRow = 0;
		/** How many blocks a pixel is wide, and how much of the window has come in from above. */
		float minimapScale = 1.f, minimapShown = 1.f;

		/** Reads part of the map. Returns whether anything looks different now. */
		bool ReadMinimap(int x0, int y0, int width, int height, int step);
		bool UpdateMinimap(int x0, int y0, int step);

		void DrawHurtFlash(Gfx &gfx, spades::client::Player &player);
		void DrawHurtRing(Gfx &gfx, spades::client::Player &player);
		/** Returns what else there is to say about it, or null. */
		const char *DrawAmmo(Gfx &gfx, spades::client::Player &player);
		void DrawHealth(Gfx &gfx, int newHealth);
		void DrawItems(Gfx &gfx, spades::client::Player &player, const State &state);
		void DrawPalette(Gfx &gfx, int selected, bool choosing);
		void DrawMinimap(Gfx &gfx, spades::client::World &world, const MapViewpoint &viewpoint);
		void DrawAlive(Gfx &gfx, spades::client::Player &player, const State &state);
		void DrawDead(Gfx &gfx, const State &state);
		void DrawHitMarker(Gfx &gfx, const State &state);
		void DrawAlert(Gfx &gfx, const State &state);
		void DrawMessages(Gfx &gfx, const State &state);
		void DrawHelp(Gfx &gfx, const State &state);
	};

	/**
	 * What somebody points at: a diamond, `size` from its middle to each corner. Waves run
	 * away from it when it is new, and then now and then. Colours are 0 to 255.
	 */
	void DrawDiamond(Gfx &gfx, float x, float y, float size, spades::IntVector3 color,
	                 float opacity, float age);

	/**
	 * Marks players, bases and flags. The block `x0`, `y0` of the map is at `left`,
	 * `top`, and a block is `scaleX` by `scaleY` big.
	 */
	void DrawMapIcons(Gfx &gfx, spades::client::World &world, const MapViewpoint &viewpoint,
	                  float x0, float y0, float left, float top, float scaleX, float scaleY,
	                  float width, float height);
} // namespace ps2
