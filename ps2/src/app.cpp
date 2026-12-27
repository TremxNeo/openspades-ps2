// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "app.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <vector>

#include "controls_screen.h"
#include "language.h"
#include "offline_game.h"
#include "online_game.h"
#ifdef OPENSPADES_WEBRTC
#include "../webrtc/system.h"
#endif

namespace ps2 {
	using namespace colors;

	App::App(const unsigned char *vxl, std::size_t size, Settings &settings, const Assets &assets,
	         Audio &audio, Network &network, Hooks hooks)
	    : vxl(vxl), vxlSize(size), settings(settings), assets(assets), audio(audio),
	      network(network), hooks(std::move(hooks)), menu(Menu::Context::Title),
	      servers(network) {}

	App::~App() {}

	void App::Start() {
		SetLanguage(settings.language);
		loading = "Loading...";
		servers.Read(hooks.readServers());
		OpenTitle();
	}

#pragma mark - Changing between the menu and the game

	void App::Load(const char *text) {
		loading = text;
		// The last pictures may still be on their way to the TV.
		for (int i = 0; i < 3; i++)
			hooks.redraw();
		title.reset();
		game.reset();
	}

	void App::OpenTitle() {
		Load("Loading...");
		title.reset(new TitleScene(vxl, vxlSize));
		loading.clear();
	}

	void App::PlayOffline() {
		Load("Loading the map...");
		game.reset(new OfflineGame(vxl, vxlSize, settings, assets, audio));
		loading.clear();
	}

	void App::Join(const ServerEntry &server) {
		Load("Connecting...");
		KeepServers(true);
		try {
			const spades::ServerAddress address(server.address,
			                                    server.version == "0.76"
			                                      ? spades::ProtocolVersion::v076
			                                      : spades::ProtocolVersion::v075);
			game.reset(new OnlineGame(address, server.name, settings, assets, audio, hooks.redraw));
		} catch (const std::exception &e) {
			message = e.what();
			OpenTitle();
		}
		loading.clear();
	}

	void App::EditName() {
		typing = Typing::Name;
		keyboard.Open(Tr("Your name, for the next server that you join"), settings.name,
		              Settings::MaxName);
	}

	void App::KeepServers(bool always) {
		// see `Save`
		if (network.GetState() == Network::State::Starting || !servers.IsWorthKeeping(always))
			return;
		hooks.keepServers(servers.Write());
		servers.Kept();
	}

	void App::Save() {
		if (network.GetState() == Network::State::Starting)
			message = Tr("The network is just starting. Try again in a moment.");
		else
			message = Tr(hooks.save());
	}

#pragma mark - Every frame

	void App::Update(float dt, const PadState &pad) {
		SetLanguage(settings.language);
		const MenuInput::Buttons buttons = menuInput.Update(dt, pad);
		padConnected = pad.connected;
#ifdef OPENSPADES_WEBRTC
		if (buttons.pressed)
			webrtc_stir(&pad, sizeof(pad));
#endif
		if (!message.empty()) {
			if (buttons.pressed & (ButtonCross | ButtonCircle | ButtonStart))
				message.clear();
			UpdateGame(dt, PadState());
			if (title)
				title->Update(dt);
			return;
		}
		if (keyboard.IsOpen()) {
			if (keyboard.Update(dt, buttons) == Keyboard::Result::Done)
				HandleTyped();
			UpdateGame(dt, PadState());
			if (title)
				title->Update(dt);
			return;
		}
		if (game)
			UpdateGame(dt, pad);
		else
			UpdateMenu(dt, buttons);
	}

	void App::UpdateGame(float dt, const PadState &pad) {
		if (!game)
			return;
		PadState shown = pad;
		shown.connected = padConnected;
		game->Update(dt, shown);
		switch (game->TakeRequest()) {
			case Game::Request::Leave:
				message = game->GetEndReason();
				keyboard.Close();
				OpenTitle();
				break;
			case Game::Request::EditName: EditName(); break;
			case Game::Request::SaveSettings: Save(); break;
			default: break;
		}
	}

	void App::HandleTyped() {
		std::string text = keyboard.GetText();
		// blanks at the ends would not be seen
		while (!text.empty() && text.back() == ' ')
			text.pop_back();
		text.erase(0, std::min(text.find_first_not_of(' '), text.size()));
		if (text.empty())
			return;
		if (typing == Typing::Name) {
			settings.name = text;
		} else {
			settings.address = text;
			servers.Find(text, keyboard.GetOption() ? "0.76" : "0.75");
		}
	}

	void App::UpdateMenu(float dt, const MenuInput::Buttons &buttons) {
		title->Update(dt);
		switch (screen) {
			case Screen::Main:
				if (buttons.repeated & ButtonUp)
					item = (item + NumItems - 1) % NumItems;
				if (buttons.repeated & ButtonDown)
					item = (item + 1) % NumItems;
				if (!(buttons.pressed & (ButtonCross | ButtonStart)))
					break;
				switch (item) {
					case ItemServers:
						// only now, so that everything else works without a network
						if (network.GetState() == Network::State::Off)
							network.Start(!settings.cardNetwork);
						screen = Screen::Servers;
						break;
					case ItemOffline: PlayOffline(); break;
					case ItemSettings:
						menu.SetOpen(true);
						screen = Screen::Settings;
						break;
					case ItemControls: screen = Screen::Controls; break;
					case ItemCredits: screen = Screen::Credits; break;
				}
				break;
			case Screen::Servers:
				switch (servers.Update(dt, buttons)) {
					case ServerList::Result::Join: Join(servers.GetChosen()); break;
					case ServerList::Result::TypeAddress:
						typing = Typing::Address;
#ifdef OPENSPADES_WEBRTC
						keyboard.Open(Tr("Address of a server, or a friend's code (and password)"),
						              settings.address, 60, {"0.75", "0.76"});
#else
						keyboard.Open(Tr("Address of a server"), settings.address, 60, {"0.75", "0.76"});
#endif
						break;
					case ServerList::Result::Close:
						KeepServers(false);
						screen = Screen::Main;
						break;
					default: break;
				}
				break;
			case Screen::Settings: {
				const bool cardNetwork = settings.cardNetwork;
				const Menu::Action action = menu.Update(dt, buttons, settings);
				if (action == Menu::Action::EditName)
					EditName();
				else if (action == Menu::Action::Save)
					Save();
				if (cardNetwork != settings.cardNetwork &&
				    network.GetState() != Network::State::Off)
					message =
					  Tr("The network is on already. This counts when you start the game again.");
				if (!menu.IsOpen())
					screen = Screen::Main;
				break;
			}
			case Screen::Controls:
			case Screen::Credits:
				if (buttons.pressed)
					screen = Screen::Main;
				break;
		}
	}

#pragma mark - Drawing

	void App::Render(Gfx &gfx) {
		const float center = ViewW * 0.5f;
		if (!loading.empty()) {
			gfx.SetSqueeze(1.f, 0.f);
			gfx.Rect(0, 0, ViewW + 1, ViewH + 1, RGBA(0, 0, 0));
			DrawLogo(gfx, assets, center, 142.f, 250.f, settings.IsWide());
			gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
			DrawTextCentered(gfx, center, 236.f, Tr(loading), Grey);
			return;
		}
		if (game) {
			game->Render(gfx);
		} else if (title) {
			title->Draw(gfx, settings);
			switch (screen) {
				case Screen::Main: DrawMain(gfx); break;
				case Screen::Servers: servers.Draw(gfx, settings.IsWide()); break;
				case Screen::Settings: menu.Draw(gfx, settings); break;
				case Screen::Controls:
					DrawControls(gfx, settings.IsWide(), true);
					DrawTextCentered(gfx, center, ControlsEnd + 22.f, Tr("Circle: back"), Grey);
					break;
				case Screen::Credits: DrawCredits(gfx); break;
			}
			gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
			if (!padConnected)
				DrawTextCentered(gfx, center, 24.f, Tr("Plug a controller into port 1"), Yellow);
		}
		keyboard.Draw(gfx, settings.IsWide());
		if (!message.empty())
			DrawMessage(gfx);
	}

	void App::DrawMain(Gfx &gfx) {
		static const char *const names[NumItems] = {"Servers", "Play offline", "Controls", "Settings",
		                                            "Credits"};
		const float center = ViewW * 0.5f;
		DrawLogo(gfx, assets, center, 80.f, 330.f, settings.IsWide());
		gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
		constexpr float W = 220.f, RowHeight = 30.f;
		float y = 212.f;
		gfx.Rect(center - W * 0.5f, y - 10.f, W, NumItems * RowHeight + 16.f, Panel);
		for (int i = 0; i < NumItems; i++) {
			if (i == item)
				gfx.Rect(center - W * 0.5f + 8.f, y - 3.f, W - 16.f, RowHeight - 4.f, Selected);
			DrawTextCentered(gfx, center, y, Tr(names[i]), i == item ? Yellow : White);
			y += RowHeight;
		}
		DrawTextCentered(gfx, center, ViewH - 44.f,
		                 Tr("PlayStation 2 port. Not an official release."), Grey);
	}

	void App::DrawCredits(Gfx &gfx) {
		static const char *const lines[] = {
		  "OpenSpades",
		  "by yvt and everybody who has helped with it",
		  "Free software under the GNU GPL, version 3 or later",
		  "github.com/yvt/openspades",
		  "",
		  "Sounds: yvt, all rights reserved",
		  "Models: after Ace of Spades 0.75 by Ben Aksoy",
		  "Fonts: SquareFont by Agustin Bou,",
		  "Alte DIN 1451 by Peter Wiegel (Open Font License)",
		  "",
		  "Uses ENet, zlib, JsonCpp, PS2SDK, gsKit and lwIP",
		  "This PlayStation 2 port is not made or supported by yvt.",
		};
		constexpr int Count = sizeof(lines) / sizeof(lines[0]);
		constexpr float W = 440.f, RowHeight = 21.f, H = Count * RowHeight + 56.f;
		const float center = ViewW * 0.5f;
		float y = (ViewH - H) * 0.5f;
		gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
		gfx.Rect(center - W * 0.5f, y, W, H, Panel);
		y += 14.f;
		for (int i = 0; i < Count; i++, y += RowHeight)
			DrawTextCentered(gfx, center, y, lines[i], i == 0 ? Yellow : White);
		DrawTextCentered(gfx, center, y + 8.f, Tr("Circle: back"), Grey);
	}

	void App::DrawMessage(Gfx &gfx) {
		constexpr float W = 420.f, RowHeight = 21.f;
		// whole words, as many as fit into a line
		std::vector<std::string> lines(1);
		std::string word;
		const std::string text = PlainText(message) + ' ';
		for (char c : text) {
			if (!std::isspace(static_cast<unsigned char>(c))) {
				word += c;
				continue;
			}
			const std::string longer = lines.back().empty() ? word : lines.back() + ' ' + word;
			if (TextWidth(longer.c_str()) > W - 40.f && !lines.back().empty())
				lines.push_back(word);
			else
				lines.back() = longer;
			word.clear();
		}
		if (lines.size() > 8)
			lines.resize(8);

		const float center = ViewW * 0.5f, height = lines.size() * RowHeight + 60.f;
		float y = (ViewH - height) * 0.5f;
		gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
		gfx.Rect(center - W * 0.5f, y, W, height, RGBA(0, 0, 0, 116));
		y += 16.f;
		for (const std::string &line : lines) {
			DrawTextCentered(gfx, center, y, FitText(line, W - 24.f).c_str(), White);
			y += RowHeight;
		}
		DrawTextCentered(gfx, center, y + 8.f, Tr("Cross: go on"), Grey);
	}
} // namespace ps2
