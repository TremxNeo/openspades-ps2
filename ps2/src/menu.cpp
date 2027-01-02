// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "menu.h"

#include <algorithm>
#include "button_icons.h"
#include "language.h"

namespace ps2 {
	namespace {
		enum Item {
			End,
			/** Leaves some room before the next line. */
			Gap,

			Close,
			Gun,
			Respawn,
			Daytime,
			TeamAndGun,
			Buttons,
			LeaveOffline,
			LeaveServer,

			Tongue,
			LookSpeed,
			AimSpeed,
			Assist,
			LookUpDown,
			Crouch,
			Speed,
			Damage,
			Walls,

			VideoMode,
			Shape,
			Smoothing,
			Distance,
			OfflineDistance,
			Field,
			Sunlight,
			Fog,
			Water,
			Plants,
			Sky,
			Glow,
			Flare,
			Blur,

			Name,
			JoinMessage,
			Network,
			Team,
			Tags,

			Save
		};
		struct Page {
			const char *name;
			Item items[20];
		};

		constexpr Page OfflinePage = {"GAME", {Close, Gun, Respawn, Daytime, Buttons, Gap, LeaveOffline}};
		constexpr Page OnlinePage = {"GAME", {Close, TeamAndGun, Buttons, Gap, LeaveServer}};
		constexpr Page ControlsPage = {
		  "CONTROLS", {LookSpeed, AimSpeed, Assist, LookUpDown, Crouch, Gap,
		               Tongue, Speed, Damage, Walls, Gap, Save}};
		constexpr Page GraphicsPage = {"GRAPHICS",
		                               {VideoMode, Shape, Smoothing, Distance, OfflineDistance, Field, Gap,
		                                Sunlight, Fog, Water, Plants, Sky, Glow, Flare, Blur, Gap,
		                                Save}};
		constexpr Page NetworkPage = {"ONLINE", {Name, JoinMessage, Network, Team, Tags, Gap, Save}};

		constexpr int MaxPages = 4;
		constexpr const Page *Pages[3][MaxPages] = {
		  {&ControlsPage, &GraphicsPage, &NetworkPage, nullptr},
		  {&OfflinePage, &ControlsPage, &GraphicsPage, &NetworkPage},
		  {&OnlinePage, &ControlsPage, &GraphicsPage, &NetworkPage}};

		int CountLines(const Page &page) {
			int n = 0;
			for (const Item *i = page.items; *i != End; i++)
				n += *i != Gap;
			return n;
		}
		Item GetItem(const Page &page, int line) {
			for (const Item *i = page.items;; i++)
				if (*i != Gap && line-- == 0)
					return *i;
		}

		const char *NameOf(Item item) {
			switch (item) {
				case Close: return "Back to the game";
				case Gun: return "Gun";
				case Respawn: return "Respawn";
				case Daytime: return "Time of day";
				case TeamAndGun: return "Team and gun";
				case Buttons: return "Controls";
				case LeaveOffline: return "Main menu";
				case LeaveServer: return "Leave the server";
				case Tongue: return "Language";
				case LookSpeed: return "Look speed";
				case AimSpeed: return "Aiming speed";
				case Assist: return "Aim assist";
				case LookUpDown: return "Look up / down";
				case Crouch: return "Crouch";
				case Speed: return "FPS counter";
				case Damage: return "Hit numbers";
				case Walls: return "Echo and walls";
				case VideoMode: return "Video mode";
				case Shape: return "Screen shape";
				case Smoothing: return "Smooth edges";
				case Distance: return "Distance online";
				case OfflineDistance: return "Distance offline";
				case Field: return "Field of view";
				case Sunlight: return "Sun and shade";
				case Fog: return "Fog";
				case Water: return "Water";
				case Plants: return "Grass";
				case Sky: return "Clouds";
				case Glow: return "Glow";
				case Flare: return "Lens flare";
				case Blur: return "Motion blur";
				case Name: return "Your name";
				case JoinMessage: return "When joining";
				case Network: return "Network";
				case Team: return "Compass and team";
				case Tags: return "Name tags";
				case Save: return "Save settings";
				default: return "";
			}
		}

		/** The value of an item in words. */
		std::string Describe(Item item, const Settings &s) {
			static const char *const videoModes[Settings::NumVideoModes] = {
			  "480i (interlaced)", "480p", "720p"};
			auto onOff = [](bool v) { return Tr(v ? "On" : "Off"); };
			switch (item) {
				case Gun: {
					const char *const gun = Tr(Settings::GunNames[s.nextGun]);
					return s.nextGun == s.gun ? gun : Say("{0}, next life", gun);
				}
				case Daytime: return Tr(s.offlineNight ? "Night" : "Day");
				case Tongue: return LanguageNames[s.language];
				case Assist: return Tr(Settings::AssistNames[s.assist]);
				case LookUpDown: return Tr(s.invertLook ? "Inverted" : "Normal");
				case Crouch: return Tr(s.holdToCrouch ? "Hold " ICON_CIRCLE : "Press " ICON_CIRCLE);
				case Speed: return onOff(s.showSpeed);
				case Damage: return onOff(s.damageNumbers);
				case Walls: return Tr(s.echo ? "Change sounds" : "Off");
				case VideoMode: return s.video == Settings::Video::Interlaced480
					                         ? Tr(videoModes[0])
					                         : videoModes[static_cast<int>(s.video)];
				case Shape: return s.IsWide() ? Tr("16:9 wide") : "4:3";
				case Smoothing: return s.smoothing < 2 ? Tr(Settings::SmoothingNames[s.smoothing])
					                              : Settings::SmoothingNames[s.smoothing];
				case Distance: 
				case OfflineDistance:
					return Say("{0} blocks", std::to_string(Settings::Distances[item == Distance
					                                                              ? s.distance
					                                                              : s.offlineDistance]));
				case Field: return std::to_string(Settings::Fields[s.field]);
				case Sunlight: return Tr(s.sunlight ? "Shadows" : "Simple");
				case Fog: return Tr(s.naturalFog ? "Natural" : "Simple");
				case Water: return Tr(s.waves ? "Waves" : "Simple");
				case Plants: return onOff(s.grass);
				case Sky: return onOff(s.clouds);
				case Glow: return onOff(s.glow);
				case Flare: return onOff(s.lensFlare);
				case Blur: return onOff(s.motionBlur);
				case Name: return s.name;
				case JoinMessage:
					return s.joinMessage ? Say("Say \"{0}\"", Settings::JoinMessage) : Tr("Say nothing");
				case Network: return Tr(s.cardNetwork ? "From memory card" : "Automatic");
				case Team: return Tr(s.teamMarkers ? "If the server allows it" : "Off");
				case Tags: return Tr(Settings::NameTagNames[s.nameTags]);
				case Save: return Tr("to the memory card");
				default: return "";
			}
		}

		/** TVs can take a few seconds to show a new mode. */
		constexpr float ConfirmTime = 12.f;
		constexpr float Left = 28.f, RowHeight = 21.f;
	} // namespace

	int Menu::GetNumPages() const {
		int n = 0;
		while (n < MaxPages && Pages[static_cast<int>(context)][n])
			n++;
		return n;
	}

	void Menu::SetOpen(bool v) {
		open = v;
		page = line = 0;
	}

	Menu::Action Menu::Update(float dt, const MenuInput::Buttons &buttons, Settings &settings) {
		const uint32_t pressed = buttons.pressed;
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
		if ((pressed & ButtonStart) || (open && (pressed & ButtonCircle))) {
			// the main menu opens this one itself
			if (open || context != Context::Title)
				SetOpen(!open);
			return Action::None;
		}
		if (!open)
			return Action::None;

		if (pressed & (ButtonL1 | ButtonR1)) {
			const int n = GetNumPages();
			page = (page + ((pressed & ButtonR1) ? 1 : n - 1)) % n;
			line = 0;
			return Action::None;
		}
		const Page &shown = *Pages[static_cast<int>(context)][page];
		const int count = CountLines(shown);
		if (buttons.repeated & ButtonUp)
			line = (line + count - 1) % count;
		if (buttons.repeated & ButtonDown)
			line = (line + 1) % count;

		const bool confirm = (pressed & ButtonCross) != 0;
		// only the speeds follow a held button
		const int slide =
		  (buttons.repeated & ButtonRight) ? 1 : (buttons.repeated & ButtonLeft) ? -1 : 0;
		const int step = (confirm || (pressed & ButtonRight)) ? 1 : (pressed & ButtonLeft) ? -1 : 0;
		auto adjust = [&](int &value) {
			value = std::max(1, std::min(value + slide, static_cast<int>(Settings::MaxSpeed)));
		};
		auto choose = [&](int &value, int count) { value = (value + step + count) % count; };
		auto flip = [&](bool &value) { value = value != (step != 0); };

		switch (GetItem(shown, line)) {
			case LookSpeed: adjust(settings.lookSpeed); break;
			case AimSpeed: adjust(settings.aimSpeed); break;
			case Tongue: choose(settings.language, NumLanguages); break;
			case Assist: choose(settings.assist, Settings::NumAssists); break;
			case LookUpDown: flip(settings.invertLook); break;
			case Crouch: flip(settings.holdToCrouch); break;
			case Speed: flip(settings.showSpeed); break;
			case Damage: flip(settings.damageNumbers); break;
			case Walls: flip(settings.echo); break;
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
			case Smoothing: choose(settings.smoothing, Settings::NumSmoothings); break;
			case Distance: choose(settings.distance, Settings::NumOnlineDistances); break;
			case OfflineDistance: choose(settings.offlineDistance, Settings::NumDistances); break;
			case Field: choose(settings.field, Settings::NumFields); break;
			case Sunlight: flip(settings.sunlight); break;
			case Fog: flip(settings.naturalFog); break;
			case Water: flip(settings.waves); break;
			case Plants: flip(settings.grass); break;
			case Sky: flip(settings.clouds); break;
			case Glow: flip(settings.glow); break;
			case Flare: flip(settings.lensFlare); break;
			case Blur: flip(settings.motionBlur); break;
			case Gun: choose(settings.nextGun, Settings::NumGuns); break;
			case Daytime: flip(settings.offlineNight); break;
			case JoinMessage: flip(settings.joinMessage); break;
			case Network: flip(settings.cardNetwork); break;
			case Team: flip(settings.teamMarkers); break;
			case Tags: choose(settings.nameTags, Settings::NumNameTags); break;

			case Name: return confirm ? Action::EditName : Action::None;
			case Save: return confirm ? Action::Save : Action::None;
			default: {
				if (!confirm)
					break;
				const Item item = GetItem(shown, line);
				open = false;
				return item == Respawn      ? Action::Respawn
				       : item == TeamAndGun ? Action::TeamAndGun
				       : item == Buttons    ? Action::ButtonList
				       : item == Close      ? Action::None
				                            : Action::Leave;
			}
		}
		return Action::None;
	}

	void Menu::Draw(Gfx &gfx, const Settings &settings) const {
		using namespace colors;
		const float squeeze = settings.IsWide() ? WideSqueeze : 1.f;

		if (confirmTime > 0.f) {
			gfx.SetSqueeze(squeeze, ViewW * 0.5f);
			const std::string left = Say("Going back in {0} seconds",
			                             std::to_string(static_cast<int>(confirmTime) + 1));
			const char *const lines[3] = {Tr("Can you see this well?"),
			                              Tr(ICON_CROSS " keep it   " ICON_CIRCLE " go back"),
			                              left.c_str()};
			gfx.Rect(ViewW * 0.5f - 160.f, ViewH * 0.5f - 46.f, 320.f, 92.f, Panel);
			for (int i = 0; i < 3; i++)
				DrawTextCentered(gfx, ViewW * 0.5f, ViewH * 0.5f - 34.f + i * 26.f, lines[i],
				                 i == 1 ? Yellow : White);
			return;
		}
		if (!open)
			return;

		// at the side, so that the effect of a setting can be seen
		gfx.SetSqueeze(squeeze, 0.f);
		const Page &shown = *Pages[static_cast<int>(context)][page];
		float height = RowHeight + 46.f;
		for (const Item *i = shown.items; *i != End; i++)
			height += *i == Gap ? RowHeight * 0.5f : RowHeight;
		const char *const hint =
		  Tr(context == Context::Title
		       ? ICON_L1 ICON_R1 " page   " ICON_CROSS " change   " ICON_CIRCLE " back"
		       : ICON_L1 ICON_R1 " page   " ICON_CROSS " change   " ICON_START " close");
		// some languages need longer words
		float valueX = Left + 146.f, headerWidth = 0.f;
		for (const Item *i = shown.items; *i != End; i++)
			valueX = std::max(valueX, Left + 34.f + TextWidth(Tr(NameOf(*i))));
		for (int i = 0; i < GetNumPages(); i++)
			headerWidth += TextWidth(Tr(Pages[static_cast<int>(context)][i]->name)) + 14.f;
		const float width =
		  std::max({valueX - Left + 198.f, headerWidth + 10.f, TextWidth(hint) + 24.f});
		float y = (ViewH - height) * 0.5f;
		gfx.Rect(Left, y, width, height, Panel);
		y += 10.f;
		float x = Left + 12.f;
		for (int i = 0; i < GetNumPages(); i++)
			x += DrawText(gfx, x, y, Tr(Pages[static_cast<int>(context)][i]->name),
			              i == page ? White : Grey) +
			     14.f;
		y += RowHeight + 6.f;

		int n = 0;
		for (const Item *i = shown.items; *i != End; i++) {
			if (*i == Gap) {
				y += RowHeight * 0.5f;
				continue;
			}
			const uint32_t color = n == line ? Yellow : White;
			if (n++ == line)
				gfx.Rect(Left + 6.f, y - 2.f, width - 12.f, RowHeight - 1.f, Selected);
			DrawText(gfx, Left + 18.f, y, Tr(NameOf(*i)), color);
			if (*i == LookSpeed || *i == AimSpeed) {
				const int value = *i == LookSpeed ? settings.lookSpeed : settings.aimSpeed;
				for (int j = 0; j < Settings::MaxSpeed; j++)
					gfx.Rect(valueX + j * 16.f, y + 3.f, 12.f, 10.f, j < value ? color : Grey);
			} else {
				DrawText(gfx, valueX, y,
				         FitText(Describe(*i, settings), Left + width - 8.f - valueX).c_str(), color);
			}
			y += RowHeight;
		}
		DrawText(gfx, Left + 12.f, y + 8.f, hint, Grey);
	}
} // namespace ps2
