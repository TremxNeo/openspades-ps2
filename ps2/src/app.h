// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "assets.h"
#include "audio.h"
#include "controls.h"
#include "game.h"
#include "gfx.h"
#include "keyboard.h"
#include "menu.h"
#include "network.h"
#include "server_list.h"
#include "settings.h"
#include "title_scene.h"
#include "ui.h"

namespace ps2 {
	/** The main menu, and whatever is started from it. */
	class App {
	public:
		struct Hooks {
			/** Shows a new picture, with `Render`, while something takes long. */
			std::function<void()> redraw;
			/** Keeps the settings. Returns what the player should know about that. */
			std::function<std::string()> save;
			/** The servers of the last time, from the memory card, or nothing. And back. */
			std::function<std::string()> readServers;
			std::function<void(const std::string &)> keepServers;
		};

		/** `vxl` is the map for the menu and for playing offline. */
		App(const unsigned char *vxl, std::size_t size, Settings &settings, const Assets &assets,
		    Audio &audio, Network &network, Hooks hooks);
		~App();

		/** Has to come once, and takes a moment. */
		void Start();
		void Update(float dt, const PadState &pad);
		void Render(Gfx &gfx);

		/** Whether a picture takes as long as usual, for choosing its quality. */
		bool IsWorldShown() const { return game && game->IsWorldShown(); }
		bool IsZoomed() const { return game && game->IsZoomed(); }
		/** Has to follow a change of the video mode. */
		void RefreshPictures() {
			if (game)
				game->RefreshPictures();
		}
		void SetSpeed(int framesPerSecond, float gameTime, float drawTime, int samples,
		              int numFaces) {
			if (game)
				game->SetSpeed(framesPerSecond, gameTime, drawTime, samples, numFaces);
		}
		/** How many seconds the CPU has worked on the last picture. */
		void SetBusy(float seconds) {
			if (game)
				game->SetBusy(seconds);
		}
		/** Something that the player should know. */
		void Tell(const std::string &text) { message = text; }

		/** Null while the main menu is shown. */
		Game *GetGame() { return game.get(); }

	private:
		enum class Screen { Main, Servers, Settings, Controls, Credits };
		enum Item { ItemServers, ItemOffline, ItemControls, ItemSettings, ItemCredits, NumItems };
		/** What the keyboard is for. */
		enum class Typing { Name, Address };

		const unsigned char *const vxl;
		const std::size_t vxlSize;
		Settings &settings;
		const Assets &assets;
		Audio &audio;
		Network &network;
		const Hooks hooks;

		std::unique_ptr<TitleScene> title;
		std::unique_ptr<Game> game;
		/** What takes long at the moment, or empty. */
		std::string loading;

		MenuInput menuInput;
		Menu menu;
		ServerList servers;
		Keyboard keyboard;
		Typing typing = Typing::Name;
		Screen screen = Screen::Main;
		int item = 0;
		std::string message;
		bool padConnected = true;

		void UpdateMenu(float dt, const MenuInput::Buttons &buttons);
		void UpdateGame(float dt, const PadState &pad);
		void HandleTyped();
		void EditName();
		void Save();
		/** Puts the list of servers on the memory card if it has changed. */
		void KeepServers(bool always);
		/** Frees what is there, and shows `text` until the end of `Loaded`. */
		void Load(const char *text);
		void OpenTitle();
		void PlayOffline();
		void Join(const ServerEntry &server);
		void DrawMain(Gfx &gfx);
		void DrawCredits(Gfx &gfx);
		void DrawMessage(Gfx &gfx);
	};
} // namespace ps2
