// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <deque>
#include <string>

#include <Core/Math.h>

#include "gfx.h"

namespace ps2 {
	/**
	 * What players and the server say, who killed whom, and the big messages in the
	 * middle: `client::ChatWindow` and `client::CenterMessageView`.
	 */
	class Messages {
	public:
		/** They change the colour of the text after them, as in `ChatWindow`. */
		enum Code : char {
			Team1 = 1,
			Team2 = 2,
			Spectators = 3,
			Red = 4,
			Green = 5,
			Restore = 6,
			Grey = 7,
			LastCode = 8
		};
		static std::string Colored(const std::string &text, Code code);
		static std::string TeamColored(const std::string &text, int team);

		void SetTeamColor(int team, spades::IntVector3 color);
		/** What was said before stays in the log. */
		void Clear();

		void AddChat(const std::string &text);
		void AddKill(const std::string &text) { Add(kills, text, KillWidth, 10.f, 6); }
		void AddCenter(const std::string &text);

		void Update(float dt);
		bool IsChatShown() const { return !chat.empty() && chat.back().timeLeft > 0.f; }
		/** `top` is where the list of kills begins, which is at the right border. */
		void Draw(Gfx &gfx, bool wide, float top) const;
		/** The last things that were said, even if they have faded, above `bottom`. */
		void DrawHistory(Gfx &gfx, float left, float bottom, int lines) const;

		/** The lines of the log, which are for a wide window. The oldest ones get lost. */
		static constexpr float LogWidth = 546.f, LineHeight = 17.f;
		/** The numbers of the first line that is left, and of the one after the last. */
		int GetLogBegin() const { return logEnd - static_cast<int>(log.size()); }
		int GetLogEnd() const { return logEnd; }
		/** Draws the lines from `begin` to before `end`. */
		void DrawLog(Gfx &gfx, float left, float top, int begin, int end) const;

	private:
		static constexpr float ChatWidth = 330.f, KillWidth = 260.f;
		struct Line {
			std::string text;
			/** Its colour at the start, because long messages have several lines. */
			char code;
			float timeLeft;
		};
		std::deque<Line> chat, kills, center, log;
		int logEnd = 0;
		uint32_t teamColors[3] = {RGBA(64, 96, 128), RGBA(64, 128, 64), RGBA(128, 128, 64)};

		void Add(std::deque<Line> &list, const std::string &text, float width, float seconds,
		         std::size_t most);
		uint32_t ColorOf(char code) const;
		void DrawLine(Gfx &gfx, float x, float y, const Line &line, float opacity) const;
	};
} // namespace ps2
