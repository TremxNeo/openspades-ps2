// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The menu of quick messages, without a server.

#include <string>
#include <vector>

#include "../src/pie_menu.h"
#include "check.h"

using namespace ps2;
using spades::client::Pie;
using spades::client::PieMenu;
using spades::client::PieSlice;

namespace {
	std::string Packet(int pies, const std::string &label) {
		std::string data(1, static_cast<char>(pies));
		for (int i = 0; i < pies; i++) {
			data += std::string("\x3f\0Theme\0", 8);
			for (int j = 0; j < 6; j++)
				data += std::string("\0\1", 2) + "/say %p" + std::string(1, '\0') + label +
				        std::string(1, '\0') + "Tip" + std::string(1, '\0');
		}
		return data;
	}
	bool Parses(const std::string &data) {
		std::string error;
		const bool ok = static_cast<bool>(spades::client::ParsePieMenu(data, error));
		return ok && error.empty();
	}

	struct Hand {
		PieMenuView menu;
		uint32_t held = 0;
		std::string said;

		/** Returns whether the menu is still open. */
		bool Do(uint32_t buttons, float x, float y, float seconds) {
			PadState pad;
			pad.rx = x;
			pad.ry = y;
			for (int i = 0; i < static_cast<int>(seconds * 60.f + .5f); i++) {
				pad.buttons = buttons;
				if (const PieSlice *slice = menu.Update(1.f / 60.f, pad, buttons & ~held))
					said = slice->text;
				held = buttons;
			}
			return menu.IsOpen();
		}
		void Open(const std::vector<Pie> &pies, spades::client::PieContext context) {
			said.clear();
			held = ButtonR3;
			menu.Open(pies, context);
		}
	};
} // namespace

void CheckPieMenu() {
	const std::string good = Packet(2, "Hello");
	Check(Parses(good) && Parses(std::string(1, '\0')), "a server's menu, and one without pies");
	bool refused = !Parses("") && !Parses(good + "x") &&
	               !Parses(Packet(1, "\xff\xc0\xaf")) && !Parses(Packet(1, "\xff\xed\xa0\x80"));
	for (std::size_t i = 1; i < good.size(); i++)
		refused = refused && !Parses(good.substr(0, i));
	std::string more = good;
	more[0] = '\xff';
	Check(refused && !Parses(more), "a broken one counts for nothing");

	spades::client::PieAim aim;
	aim.origin = spades::MakeVector3(1.f, 2.5f, -3.f);
	const std::string text = "%p|%b|%h|%r|%%|%x|%";
	Check(spades::client::ExpandPieText(text, -1, aim) ==
	        "|||1.00 2.50 -3.00 0.0000 0.0000 1.0000|%|%x|%",
	      "without a target, there is nothing to say about it");
	aim.block = spades::IntVector3(4, 5, 6);
	aim.point = spades::MakeVector3(4.f, 5.255f, 6.f);
	Check(spades::client::ExpandPieText("%p|%b|%h", 7, aim).substr(0, 14) == "#7|4 5 6|4.00 ",
	      "or its number and its place");

	const PieMenu &own = spades::client::BuiltInPieMenu(false);
	const auto ground = own.PiesFor(spades::client::PieContextBlock);
	Hand hand;
	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3, 0.f, 0.f, .5f);
	hand.Do(ButtonR3, .8f, -.4f, .2f);
	Check(!hand.Do(0, .8f, -.4f, .1f) && hand.said == ground[0].slices[1].text,
	      "it says what the stick points at");
	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3, 0.f, 1.f, .2f);
	hand.Do(ButtonR3, 0.f, 0.f, .1f);
	Check(!hand.Do(0, 0.f, 0.f, .1f) && hand.said == ground[0].slices[3].text,
	      "also if the stick springs back first");
	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3, 0.f, 1.f, .2f);
	hand.Do(ButtonR3, 0.f, 0.f, .5f);
	Check(!hand.Do(0, 0.f, 0.f, .1f) && hand.said.empty(), "but one can still decide not to");

	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3, 0.f, 0.f, .1f);
	const bool stays = hand.Do(0, 0.f, 0.f, 2.f) && hand.Do(0, -.8f, .4f, .2f) &&
	                   hand.Do(0, 0.f, 0.f, 1.f) && hand.said.empty();
	Check(stays && !hand.Do(ButtonCross, 0.f, 0.f, .05f) && hand.said == ground[0].slices[4].text,
	      "after a tap, it waits for cross");
	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3, 0.f, 0.f, .1f);
	hand.Do(0, 0.f, 0.f, .1f);
	hand.Do(0, -.8f, .4f, .2f);
	Check(!hand.Do(ButtonCircle, -.8f, .4f, .05f) && hand.said.empty(), "or for circle");

	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3 | ButtonR1, 0.f, -1.f, .2f);
	hand.Do(0, 0.f, -1.f, .1f);
	Check(hand.said == ground[1].slices[0].text, "R1 turns to the next ring");
	hand.Open(own.PiesFor(spades::client::PieContextEnemy), spades::client::PieContextEnemy);
	hand.Do(ButtonR3, 0.f, -1.f, .2f);
	hand.Do(0, 0.f, -1.f, .1f);
	Check(hand.said == own.PiesFor(spades::client::PieContextEnemy)[0].slices[0].text,
	      "which has nothing to do with those for an enemy");
	hand.Open(ground, spades::client::PieContextBlock);
	hand.Do(ButtonR3 | ButtonL1, 0.f, -1.f, .2f);
	hand.Do(ButtonR3, 0.f, -1.f, .2f);
	hand.Do(ButtonR3 | ButtonL1, 0.f, -1.f, .2f);
	hand.Do(0, 0.f, -1.f, .1f);
	Check(hand.said == ground.back().slices[0].text, "and is still there the next time");

	std::vector<Pie> empty(1);
	empty[0].slices[2].text = "\x01\x02";
	hand.Open(empty, spades::client::PieContextSky);
	hand.Do(ButtonR3, 0.f, -1.f, .2f);
	hand.Do(0, 0.f, -1.f, .1f);
	Check(hand.said.empty(), "an empty slice cannot be chosen");
}
