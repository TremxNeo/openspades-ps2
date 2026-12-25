// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "menu.h"

#include <algorithm>
#include <cstdio>

#include "hud.h"

namespace ps2 {
	namespace {
		enum Item {
			LookSpeed,
			AimSpeed,
			LookUpDown,
			Crouch,
			VideoMode,
			Shape,
			Detail,
			Distance,
			Field,
			Speed,
			Respawn,
			Close,
			NumItems
		};

		struct Row {
			const char *name;
			/** Shown above the item. */
			const char *heading;
		};
		const Row Rows[NumItems] = {{"Look speed", "CONTROLS"},
		                            {"Aiming speed", nullptr},
		                            {"Look up / down", nullptr},
		                            {"Crouch", nullptr},
		                            {"Video mode", "GRAPHICS"},
		                            {"Screen shape", nullptr},
		                            {"Detail", nullptr},
		                            {"View distance", nullptr},
		                            {"Field of view", nullptr},
		                            {"FPS counter", nullptr},
		                            {"Respawn", ""},
		                            {"Back to the game", nullptr}};

		const char *const VideoNames[Settings::NumVideoModes] = {"480i (interlaced)", "480p",
		                                                         "720p"};

		/** TVs can take a few seconds to show a new mode. */
		constexpr float ConfirmTime = 12.f;

		constexpr float Left = 28.f, Width = 344.f, RowHeight = 21.f;

		/** The value of an item in words. */
		void Describe(int item, const Settings &s, char (&text)[24]) {
			const char *word = "";
			switch (item) {
				case LookUpDown: word = s.invertLook ? "Inverted" : "Normal"; break;
				case Crouch: word = s.holdToCrouch ? "Hold Circle" : "Press Circle"; break;
				case VideoMode: word = VideoNames[static_cast<int>(s.video)]; break;
				case Shape: word = s.IsWide() ? "16:9 wide" : "4:3"; break;
				case Detail: word = Settings::DetailNames[s.detail]; break;
				case Distance:
					std::snprintf(text, sizeof(text), "%d blocks", Settings::Distances[s.distance]);
					return;
				case Field:
					std::snprintf(text, sizeof(text), "%d", Settings::Fields[s.field]);
					return;
				case Speed: word = s.showSpeed ? "On" : "Off"; break;
			}
			std::snprintf(text, sizeof(text), "%s", word);
		}
	} // namespace

	Menu::Action Menu::Update(float dt, uint32_t pressed, uint32_t repeated, Settings &settings) {
		if (confirmTime > 0.f) {
			confirmTime -= dt;
			if (pressed & ButtonCross) {
				confirmTime = 0.f;
			} else if (confirmTime <= 0.f || (pressed & ButtonCircle)) {
				confirmTime = 0.f;
				settings.video = previousVideo;
			}
			return Action::None;
		}
		if (pressed & ButtonStart) {
			open = !open;
			selected = 0;
			return Action::None;
		}
		if (!open)
			return Action::None;
		if (pressed & ButtonCircle) {
			open = false;
			return Action::None;
		}

		if (repeated & ButtonUp)
			selected = (selected + NumItems - 1) % NumItems;
		if (repeated & ButtonDown)
			selected = (selected + 1) % NumItems;

		const bool confirm = (pressed & ButtonCross) != 0;
		// only the speeds follow a held button
		const int slide = (repeated & ButtonRight) ? 1 : (repeated & ButtonLeft) ? -1 : 0;
		const int step = (confirm || (pressed & ButtonRight)) ? 1 : (pressed & ButtonLeft) ? -1 : 0;
		auto adjust = [&](int &value) {
			value = std::max(1, std::min(value + slide, static_cast<int>(Settings::MaxSpeed)));
		};
		auto choose = [&](int &value, int count) { value = (value + step + count) % count; };
		auto flip = [&](bool &value) { value = value != (step != 0); };

		switch (selected) {
			case LookSpeed: adjust(settings.lookSpeed); break;
			case AimSpeed: adjust(settings.aimSpeed); break;
			case LookUpDown: flip(settings.invertLook); break;
			case Crouch: flip(settings.holdToCrouch); break;
			case VideoMode:
				if (step) {
					previousVideo = settings.video;
					int mode = static_cast<int>(settings.video);
					choose(mode, Settings::NumVideoModes);
					settings.video = static_cast<Settings::Video>(mode);
					confirmTime = ConfirmTime;
				}
				break;
			case Shape: flip(settings.wideScreen); break;
			case Detail: choose(settings.detail, Settings::NumDetails); break;
			case Distance: choose(settings.distance, Settings::NumDistances); break;
			case Field: choose(settings.field, Settings::NumFields); break;
			case Speed: flip(settings.showSpeed); break;
			case Respawn:
			case Close:
				if (confirm) {
					open = false;
					return selected == Respawn ? Action::Respawn : Action::None;
				}
				break;
		}
		return Action::None;
	}

	void Menu::Draw(Gfx &gfx, const Settings &settings) const {
		const float squeeze = settings.IsWide() ? WideSqueeze : 1.f;
		const uint32_t white = RGBA(128, 128, 128), yellow = RGBA(128, 128, 64),
		               grey = RGBA(72, 72, 72), black = RGBA(0, 0, 0, 100);

		if (confirmTime > 0.f) {
			gfx.SetSqueeze(squeeze, ViewW * 0.5f);
			char text[48];
			std::snprintf(text, sizeof(text), "Going back in %d seconds",
			              static_cast<int>(confirmTime) + 1);
			const char *const lines[3] = {"Can you see this well?",
			                              "Cross: keep it   Circle: go back", text};
			gfx.Rect(ViewW * 0.5f - 160.f, ViewH * 0.5f - 46.f, 320.f, 92.f, black);
			for (int i = 0; i < 3; i++)
				DrawText(gfx, (ViewW - TextWidth(lines[i])) * 0.5f, ViewH * 0.5f - 34.f + i * 26.f,
				         lines[i], i == 1 ? yellow : white);
			return;
		}
		if (!open)
			return;

		gfx.SetSqueeze(squeeze, 0.f);
		// at the side, so that the effect of a setting can be seen
		const float height = (NumItems + 3) * RowHeight + 40.f;
		float y = (ViewH - height) * 0.5f;
		gfx.Rect(Left, y, Width, height, black);
		y += 10.f;
		for (int i = 0; i < NumItems; i++) {
			if (Rows[i].heading) {
				if (i > 0)
					y += RowHeight * 0.5f;
				DrawText(gfx, Left + 12.f, y, Rows[i].heading, grey);
				if (Rows[i].heading[0])
					y += RowHeight;
			}
			const uint32_t color = i == selected ? yellow : white;
			if (i == selected)
				gfx.Rect(Left + 6.f, y - 2.f, Width - 12.f, RowHeight - 1.f,
				         RGBA(128, 128, 128, 28));
			DrawText(gfx, Left + 18.f, y, Rows[i].name, color);

			const float valueX = Left + 164.f;
			if (i == LookSpeed || i == AimSpeed) {
				const int value = i == LookSpeed ? settings.lookSpeed : settings.aimSpeed;
				for (int j = 0; j < Settings::MaxSpeed; j++)
					gfx.Rect(valueX + j * 16.f, y + 3.f, 12.f, 10.f, j < value ? color : grey);
			} else {
				char text[24];
				Describe(i, settings, text);
				DrawText(gfx, valueX, y, text, color);
			}
			y += RowHeight;
		}
		DrawText(gfx, Left + 12.f, y + 8.f, "D-pad: choose and change   Start: close", grey);
	}
} // namespace ps2
