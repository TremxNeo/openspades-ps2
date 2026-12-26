// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What was said, and what a server can switch on, without a server.

#include <cmath>
#include <string>
#include <vector>

#include "../src/messages.h"
#include "../src/online_screens.h"
#include "check.h"

using namespace ps2;

namespace {
	void CheckChatLog(HostGfx &gfx, const std::string &out) {
		Messages messages;
		ChatLogScreen screen;
		messages.SetTeamColor(0, spades::IntVector3(0, 0, 255));
		auto say = [&](int from, int to) {
			for (int i = from; i < to; i++)
				messages.AddChat(Messages::TeamColored("Deuce", i % 2) + ": this is message " +
				                 std::to_string(i));
		};
		auto press = [&](uint32_t button) {
			MenuInput::Buttons buttons;
			buttons.pressed = buttons.repeated = button;
			screen.Update(buttons, messages);
		};
		// what shows, as a picture
		auto shot = [&](const char *name) {
			gfx.Clear();
			screen.Draw(gfx, messages, false);
			if (name)
				gfx.Save(out + "/" + name + ".ppm");
			std::vector<uint32_t> picture;
			for (int i = 0; i < HostGfx::Width * HostGfx::Height; i++)
				picture.push_back(gfx.At(i % HostGfx::Width, i / HostGfx::Width));
			return picture;
		};
		screen.Open();
		say(0, 3);
		const auto few = shot(nullptr);
		press(ButtonUp);
		press(ButtonL1);
		Check(shot(nullptr) == few, "a short chat log does not scroll");

		say(3, 60);
		messages.AddChat("A long one: " + std::string(40, 'W') + " and " + std::string(60, 'm') +
		                 " which goes on and on, so that it needs a line more");
		Check(messages.GetLogEnd() >= 62, "long messages take several lines");
		const auto newest = shot("chat_log");
		press(ButtonUp);
		const auto higher = shot(nullptr);
		press(ButtonDown);
		Check(higher != newest && shot(nullptr) == newest, "one can scroll by a line");
		press(ButtonL1);
		const auto page = shot("chat_log_page");
		messages.AddChat("Something new");
		const auto after = shot(nullptr);
		// only the bar at the right, which shows where one is, may move
		std::size_t moved = 0;
		for (std::size_t i = 0; i < page.size(); i++)
			moved += page[i] != after[i];
		Check(moved < page.size() / 100, "new messages do not move what one reads");
		press(ButtonR1);
		press(ButtonR1);
		const auto end = shot(nullptr);
		messages.AddChat("Something newer");
		Check(shot(nullptr) != end, "but at the end, one sees them");

		say(60, 1000);
		messages.Clear();
		Check(messages.GetLogEnd() - messages.GetLogBegin() == 300 && !messages.IsChatShown(),
		      "the log keeps the last 300 lines, also in the next round");
		for (int i = 0; i < 50; i++)
			press(ButtonL1);
		const auto oldest = shot(nullptr);
		press(ButtonL1);
		Check(shot(nullptr) == oldest, "and has an end at the top");
	}
} // namespace

void CheckServerParts(HostGfx &gfx, const std::string &out) { CheckChatLog(gfx, out); }
