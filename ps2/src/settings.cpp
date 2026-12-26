// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "settings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "language.h"

namespace ps2 {
	namespace {
		struct Number {
			const char *name;
			int Settings::*value;
			int lowest, count;
		};
		struct Switch {
			const char *name;
			bool Settings::*value;
		};
		struct Text {
			const char *name;
			std::string Settings::*value;
			std::size_t longest;
		};
		constexpr Number Numbers[] = {
		  {"look_speed", &Settings::lookSpeed, 1, Settings::MaxSpeed},
		  {"aim_speed", &Settings::aimSpeed, 1, Settings::MaxSpeed},
		  {"gun", &Settings::nextGun, 0, Settings::NumGuns},
		  {"smooth_edges", &Settings::smoothing, 0, Settings::NumSmoothings},
		  {"distance", &Settings::distance, 0, Settings::NumOnlineDistances},
		  {"offline_distance", &Settings::offlineDistance, 0, Settings::NumDistances},
		  {"field_of_view", &Settings::field, 0, Settings::NumFields},
		  {"language", &Settings::language, 0, NumLanguages},
		  {"assist", &Settings::assist, 0, Settings::NumAssists},
		  {"name_tags", &Settings::nameTags, 0, Settings::NumNameTags},
		};
		constexpr Switch Switches[] = {
		  {"invert_look", &Settings::invertLook},   {"hold_to_crouch", &Settings::holdToCrouch},
		  {"wide_screen", &Settings::wideScreen},   {"sunlight", &Settings::sunlight},
		  {"natural_fog", &Settings::naturalFog},   {"waves", &Settings::waves},
		  {"glow", &Settings::glow},                {"lens_flare", &Settings::lensFlare},
		  {"motion_blur", &Settings::motionBlur},   {"show_speed", &Settings::showSpeed},
		  {"join_message", &Settings::joinMessage}, {"card_network", &Settings::cardNetwork},
		  {"damage_numbers", &Settings::damageNumbers},
		  {"team_markers", &Settings::teamMarkers},
		  {"echo", &Settings::echo},                {"clouds", &Settings::clouds},
		  {"grass", &Settings::grass},              {"offline_night", &Settings::offlineNight},
		};
		constexpr Text Texts[] = {
		  {"name", &Settings::name, Settings::MaxName},
		  {"address", &Settings::address, 63},
		};
	} // namespace

	std::string WriteSettings(const Settings &settings) {
		std::string out = "OpenSpades PS2\n";
		auto line = [&](const char *name, const std::string &value) {
			out += std::string(name) + " " + value + "\n";
		};
		for (const Number &n : Numbers)
			line(n.name, std::to_string(settings.*n.value));
		for (const Switch &s : Switches)
			line(s.name, settings.*s.value ? "1" : "0");
		for (const Text &t : Texts)
			line(t.name, settings.*t.value);
		line("video", std::to_string(static_cast<int>(settings.video)));
		line("small_map", std::to_string(static_cast<int>(settings.smallMap)));
		return out;
	}

	void ReadSettings(const char *text, std::size_t size, Settings &settings) {
		const std::string all(text, size);
		for (std::size_t start = 0; start < all.size();) {
			const std::size_t end = std::min(all.find('\n', start), all.size());
			std::string line = all.substr(start, end - start);
			start = end + 1;
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			const std::size_t blank = line.find(' ');
			if (blank == std::string::npos)
				continue;
			const std::string name = line.substr(0, blank), value = line.substr(blank + 1);

			for (const Text &t : Texts)
				if (name == t.name && value.size() <= t.longest &&
				    std::all_of(value.begin(), value.end(), [](char c) { return c >= ' ' && c <= '~'; }))
					settings.*t.value = value;
			char *rest;
			const long number = std::strtol(value.c_str(), &rest, 10);
			if (rest == value.c_str() || *rest)
				continue;
			for (const Number &n : Numbers)
				if (name == n.name && number >= n.lowest && number < n.lowest + n.count)
					settings.*n.value = static_cast<int>(number);
			for (const Switch &s : Switches)
				if (name == s.name)
					settings.*s.value = number != 0;
			if (name == "aim_assist" && number == 0) // a switch until build 12
				settings.assist = 0;
			if (name == "video" && number >= 0 && number < Settings::NumVideoModes)
				settings.video = static_cast<Settings::Video>(number);
			if (name == "small_map" && number >= 0 && number < 3)
				settings.smallMap = static_cast<Settings::SmallMap>(number);
		}
		if (settings.name.empty())
			settings.name = Settings().name;
	}
} // namespace ps2
