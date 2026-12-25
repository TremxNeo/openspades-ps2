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

	/** Everybody's score, and what was said: `client::ScoreboardView`. */
	void DrawScores(Gfx &gfx, spades::client::World &world, const Messages &messages, int ping,
	                bool wide);
} // namespace ps2
