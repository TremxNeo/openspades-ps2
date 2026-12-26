// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/World.h>

#include "gfx.h"
#include "messages.h"
#include "settings.h"
#include "ui.h"

namespace ps2 {
	/** Where players choose their team and gun: `client::LimboView`. */
	class TeamScreen {
	public:
		enum class Result { None, Chosen, Cancelled };
		/** 2 is for spectators. */
		enum { NumTeams = 3 };

		void Open(int team, bool cancellable) {
			this->team = team;
			this->cancellable = cancellable;
			open = true;
		}
		void Close() { open = false; }
		bool IsOpen() const { return open; }
		int GetTeam() const { return team; }

		/** Stays open until `Close`, because the server may not answer at once. */
		Result Update(const MenuInput::Buttons &buttons, Settings &settings);
		void Draw(Gfx &gfx, spades::client::World &world, const Settings &settings) const;

	private:
		bool open = false, cancellable = false;
		int team = 0;
	};

	/** All that was said on this server, to scroll through: `ChatLogWindow` in the PC version. */
	class ChatLogScreen {
	public:
		void Open() {
			open = true;
			end = -1;
		}
		void Close() { open = false; }
		bool IsOpen() const { return open; }

		void Update(const MenuInput::Buttons &buttons, const Messages &messages);
		void Draw(Gfx &gfx, const Messages &messages, bool wide) const;

	private:
		bool open = false;
		/** The number of the line below the last one that shows, or -1 for the newest. */
		int end = -1;
	};

	/** Everybody's score, and what was said: `client::ScoreboardView`. */
	void DrawScores(Gfx &gfx, spades::client::World &world, const Messages &messages, int ping,
	                bool wide);
} // namespace ps2
