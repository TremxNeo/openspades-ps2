// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "messages.h"

#include <algorithm>

#include "ui.h"

namespace ps2 {
	namespace {
		constexpr float MarginX = 28.f;
		/** More would hide too much of the world. */
		constexpr int MaxChatLines = 6;
		/** Those that one can scroll back to take about 100 bytes each. */
		constexpr std::size_t MaxLogLines = 300;
		/** The end of a message fades away during its last second. */
		float Fade(float timeLeft) { return std::max(0.f, std::min(timeLeft, 1.f)); }

		float LineWidth(const std::string &text) { return TextWidth(text.c_str()); }
	} // namespace

	std::string Messages::Colored(const std::string &text, Code code) {
		return static_cast<char>(code) + text + static_cast<char>(Restore);
	}
	std::string Messages::TeamColored(const std::string &text, int team) {
		return Colored(text, team == 0 ? Team1 : team == 1 ? Team2 : Spectators);
	}

	void Messages::SetTeamColor(int team, spades::IntVector3 c) {
		// dark colours would be hard to read
		auto part = [](int v) { return static_cast<uint32_t>(v * 80 / 255 + 48); };
		teamColors[team] = RGBA(part(c.x), part(c.y), part(c.z));
	}

	void Messages::Clear() {
		chat.clear();
		kills.clear();
		center.clear();
	}

	void Messages::Add(std::deque<Line> &list, const std::string &message, float width,
	                   float seconds, std::size_t most) {
		const std::string text = PlainText(message);
		Line line = {"", Restore, seconds};
		char code = Restore;
		auto finish = [&] {
			list.push_back(line);
			line = {"", code, seconds};
		};
		for (std::size_t i = 0; i < text.size(); i++) {
			const char c = text[i];
			if (c == '\n' || c == '\r') {
				finish();
				continue;
			}
			if (c > 0 && c <= LastCode)
				code = c;
			line.text += c;
			if (LineWidth(line.text) <= width)
				continue;
			// go on in the next line, with a whole word if it is not too long
			std::size_t cut = line.text.rfind(' ');
			cut = cut == std::string::npos || cut + 24 < line.text.size() ? line.text.size() - 1
			                                                             : cut + 1;
			// some letters have two bytes
			while (cut > 0 && (static_cast<unsigned char>(line.text[cut]) & 0xc0) == 0x80)
				cut--;
			const std::string rest = line.text.substr(cut);
			line.text.resize(cut);
			char codeAtCut = line.code;
			for (char d : line.text)
				if (d > 0 && d <= LastCode)
					codeAtCut = d;
			finish();
			line.text = rest;
			line.code = codeAtCut;
		}
		if (!line.text.empty())
			finish();
		while (list.size() > most)
			list.pop_front();
	}

	void Messages::AddChat(const std::string &text) {
		Add(chat, text, ChatWidth, 12.f, 12);
		std::deque<Line> lines;
		Add(lines, text, LogWidth, 0.f, MaxLogLines);
		for (Line &line : lines)
			log.push_back(std::move(line));
		logEnd += static_cast<int>(lines.size());
		while (log.size() > MaxLogLines)
			log.pop_front();
	}

	void Messages::AddCenter(const std::string &text) {
		center.push_back({FitText(PlainText(text), 440.f), Restore, 10.f});
		if (center.size() > 2)
			center.pop_front();
	}

	void Messages::Update(float dt) {
		// chat stays in the history
		for (Line &line : chat)
			line.timeLeft = std::max(line.timeLeft - dt, 0.f);
		for (std::deque<Line> *list : {&kills, &center}) {
			for (Line &line : *list)
				line.timeLeft -= dt;
			while (!list->empty() && list->front().timeLeft <= 0.f)
				list->pop_front();
		}
	}

	uint32_t Messages::ColorOf(char code) const {
		switch (code) {
			case Team1:
			case Team2:
			case Spectators: return teamColors[code - Team1];
			case Red: return RGBA(128, 40, 40);
			case Green: return RGBA(64, 128, 64);
			case Grey: return RGBA(90, 90, 90);
			default: return RGBA(128, 128, 128);
		}
	}

	void Messages::DrawLine(Gfx &gfx, float x, float y, const Line &line, float opacity) const {
		const uint32_t alpha = static_cast<uint32_t>(opacity * 128.f) << 24;
		char code = line.code;
		std::string part;
		auto draw = [&] {
			if (!part.empty())
				x += DrawText(gfx, x, y, part.c_str(), (ColorOf(code) & 0xffffffU) | alpha);
			part.clear();
		};
		for (char c : line.text) {
			if (c > 0 && c <= LastCode) {
				draw();
				code = c;
			} else {
				part += c;
			}
		}
		draw();
	}

	void Messages::Draw(Gfx &gfx, bool wide, float top) const {
		const float squeeze = wide ? WideSqueeze : 1.f;
		gfx.SetSqueeze(squeeze, 0.f);
		float y = ViewH - 84.f;
		int lines = MaxChatLines;
		for (auto line = chat.rbegin();
		     line != chat.rend() && line->timeLeft > 0.f && lines-- > 0; ++line) {
			DrawLine(gfx, MarginX, y, *line, Fade(line->timeLeft));
			y -= LineHeight;
		}

		const float right = ViewW - MarginX;
		gfx.SetSqueeze(squeeze, ViewW);
		y = top;
		for (const Line &line : kills) {
			DrawLine(gfx, right - LineWidth(line.text), y, line, Fade(line.timeLeft));
			y += LineHeight;
		}

		gfx.SetSqueeze(squeeze, ViewW * 0.5f);
		y = ViewH * 0.24f;
		for (const Line &line : center) {
			DrawLine(gfx, (ViewW - LineWidth(line.text)) * 0.5f, y, line, Fade(line.timeLeft));
			y += LineHeight + 4.f;
		}
	}

	void Messages::DrawHistory(Gfx &gfx, float left, float bottom, int lines) const {
		float y = bottom - LineHeight;
		for (auto line = chat.rbegin(); line != chat.rend() && lines-- > 0; ++line) {
			DrawLine(gfx, left, y, *line, 1.f);
			y -= LineHeight;
		}
	}

	void Messages::DrawLog(Gfx &gfx, float left, float top, int begin, int end) const {
		const int first = GetLogBegin();
		for (int i = std::max(begin, first); i < std::min(end, logEnd); i++)
			DrawLine(gfx, left, top + (i - begin) * LineHeight, log[i - first], 1.f);
	}
} // namespace ps2
