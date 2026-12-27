// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The main menu, with a network that only exists here.

#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>

#include <unistd.h>

#include "../src/app.h"
#include "../src/language.h"
#include "check.h"

using namespace ps2;

namespace {
	/** Has a list with a test server on this computer, and many that do not exist. */
	class FakeNetwork : public Network {
	public:
		void Start(bool) override { state = State::Starting; }
		void Retry() override { retries++; }
		State GetState() const override { return state; }
		Fault fault = Fault::Unknown;
		Fault GetFault() const override { return fault; }
		std::string GetDetails() const override { return "ps2dev9 296 1, bay 32 0 5, chip 11 23, 0, look 12"; }
		void Get(const std::string &host, const std::string &path) override {
			fetches++;
			if (busy || !problem.empty()) {
				job = busy ? Job::Busy : Job::Failed;
				return;
			}
			job = path == "/serverlist.json" && !down.count(host) ? Job::Done : Job::Failed;
			if (host == "checkpoint.aos.coffee" || host == "notaburner.mooo.com") {
				result = "[{\"name\": \"Only here\", \"identifier\": \"aos://" + host.substr(0, 1) +
				         "\"}, {\"name\": \"Test server\", \"identifier\": \"aos://127.0.0.1:32887\", "
				         "\"players_current\": 98, \"players_max\": 100}]";
				return;
			}
			result = "[{\"name\": \"Test server\", \"identifier\": \"aos://127.0.0.1:32887\", "
			         "\"map\": \"classicgen\", \"game_mode\": \"ctf\", \"latency\": 5, "
			         "\"players_current\": 99, \"players_max\": 100, \"game_version\": \"0.75\"}, "
			         "17, {\"name\": [], \"identifier\": {}}";
			for (int i = 0; i < 40; i++) {
				char text[400];
				std::snprintf(text, sizeof(text),
				              ", {\"name\": \"%s %d \xc3\xa9\", \"identifier\": "
				              "\"aos://%d:32887\", \"map\": \"some_map_%d\", \"game_mode\": \"%s\", "
				              "\"latency\": %d, \"players_current\": %d, \"players_max\": 32, "
				              "\"game_version\": \"0.7%d\"}",
				              i % 3 ? "A server" : "A server with a name that is far too long for it",
				              i, 100 + i, i * 7, i % 2 ? "ctf" : "babel", (i * 37) % 300,
				              (i * 11) % 33, 5 + i % 2);
				result += text;
			}
			result += "]";
		}
		void Resolve(const std::string &name) override {
			resolved = name;
			result = name == "localhost" ? "127.0.0.1" : "";
			job = result.empty() ? Job::Failed : Job::Done;
		}
		Job GetJob() const override { return job; }
		Step GetStep() const override { return step; }
		std::string GetProblem() const override {
			return problem.empty() ? "is down at the moment (error 522)" : problem;
		}
		std::string TakeResult() override {
			const std::string r = job == Job::Done ? result : "";
			job = Job::None;
			return r;
		}
		void Cancel() override { job = Job::None; }

		State state = State::Off;
		int retries = 0, fetches = 0;
		/** What the next `Get` does: nothing yet, or this problem. */
		bool busy = false;
		std::string problem;
		std::set<std::string> down;
		Step step = Step::Lookup;
		std::string resolved;

	private:
		Job job = Job::None;
		std::string result;
	};

	struct Console {
		LogAudio audio;
		Settings settings;
		FakeNetwork network;
		HostGfx &gfx;
		const std::string out;
		std::unique_ptr<App> app;
		int saves = 0;
		/** What is on the memory card. */
		std::string card;
		int cardWrites = 0;

		Console(const std::vector<unsigned char> &vxl, const Assets &assets, HostGfx &gfx,
		        const std::string &out, const std::string &card = "")
		    : gfx(gfx), out(out), card(card) {
			App::Hooks hooks;
			hooks.redraw = [this] {
				if (app)
					Draw();
			};
			hooks.save = [this] {
				saves++;
				return std::string("Saved to the memory card in slot 1.");
			};
			hooks.readServers = [this] { return this->card; };
			hooks.keepServers = [this](const std::string &text) {
				this->card = text;
				cardWrites++;
			};
			app.reset(new App(vxl.data(), vxl.size(), settings, assets, audio, network, hooks));
			app->Start();
		}
		void Draw() {
			gfx.Clear();
			app->Render(gfx);
		}
		void Save(const char *name) {
			Draw();
			gfx.Save(out + "/" + name + ".ppm");
		}
		void Idle(float seconds, bool realTime = false) { Hold(0, seconds, realTime); }
		void Hold(uint32_t buttons, float seconds, bool realTime = false) {
			PadState pad;
			pad.buttons = buttons;
			for (int i = 0; i < static_cast<int>(seconds * 60.f + 0.5f); i++) {
				app->Update(1.f / 60.f, pad);
				if (realTime)
					usleep(1000000 / 60);
			}
		}
		void Tap(uint32_t button, int times = 1) {
			for (int i = 0; i < times; i++) {
				Hold(button, 0.05f);
				Idle(0.05f);
			}
		}
	};
} // namespace

/** The list comes from three places. Any of them can be down. */
static void CheckSources() {
	FakeNetwork network;
	network.state = Network::State::Ready;
	ServerList list(network);
	const auto update = [&](float seconds) {
		for (float t = 0.f; t < seconds; t += 0.1f)
			list.Update(0.1f, MenuInput::Buttons());
	};
	const auto count = [&](const char *name) {
		int n = 0;
		for (const ServerEntry &s : list.GetServers())
			n += s.name == name;
		return n;
	};
	update(1.f);
	Check(network.fetches == 3 && count("Test server") == 1 && count("Only here") == 2 &&
	        list.GetServers().size() == 43,
	      "the lists of all sites are put together, without doubles");
	network.down = {"checkpoint.aos.coffee", "services.buildandshoot.com"};
	list.Refresh();
	update(1.f);
	Check(list.GetServers().size() == 2, "one site is enough");
	network.down.insert("notaburner.mooo.com");
	list.Refresh();
	update(1.f);
	Check(list.GetServers().size() == 2, "the last list stays if all of them are down");
	network.down.clear();
	update(6.f);
	Check(list.GetServers().size() == 43, "until one of them is back");

	const std::string text = list.Write();
	Check(list.IsWorthKeeping(false) && static_cast<int>(text.size()) <= ServerList::MostText,
	      "a new list is worth keeping");
	list.Kept();
	Check(!list.IsWorthKeeping(true), "but only once");
	FakeNetwork another;
	another.state = Network::State::Starting;
	ServerList later(another);
	later.Read(text);
	Check(later.Write() == text && later.GetServers().size() == 43 && !later.IsWorthKeeping(true),
	      "it comes back from the memory card as it was");
	MenuInput::Buttons cross;
	cross.pressed = ButtonCross;
	const std::string address = later.GetServers()[0].address;
	const bool early = later.Update(0.1f, cross) == ServerList::Result::Join;
	another.state = Network::State::Ready;
	const bool joined = later.Update(0.1f, MenuInput::Buttons()) == ServerList::Result::Join;
	Check(!early && joined && later.GetChosen().address == address,
	      "one can choose from it, and joins when the network is ready");
	for (std::size_t cut = 0; cut < text.size(); cut += 97) {
		ServerList(another).Read(text.substr(0, cut));
		ServerList(another).Read(text.substr(cut));
	}
	later.Read("OpenSpades servers 1\nx\n\t\t\t\t\t\n\n");
	Check(later.GetServers().empty(), "a broken file does no harm");
}

void CheckApp(const std::vector<unsigned char> &vxl, const Assets &assets, HostGfx &gfx,
              const std::string &out) {
	CheckSources();

	Console c(vxl, assets, gfx, out);
	c.Save("title_dark");
	c.Idle(3.f);
	c.Save("title");
	Check(!c.app->GetGame(), "the main menu comes first");
	Check(c.network.state == Network::State::Off, "without turning the network on");

	c.Tap(ButtonDown, 2);
	c.Tap(ButtonCross);
	c.Save("title_controls");
	c.settings.wideScreen = true;
	c.Save("title_controls_wide");
	c.settings.wideScreen = false;
	c.Tap(ButtonCircle);
	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	c.Save("title_settings");
	c.Tap(ButtonR1, 2);
	c.Tap(ButtonCross);
	Check(c.settings.name == "PS2Player", "there is a name to begin with");
	c.Hold(ButtonSquare, 3.f);
	c.Idle(0.1f);
	c.Tap(ButtonR1);
	c.Tap(ButtonCross);
	c.Tap(ButtonRight);
	c.Tap(ButtonCross);
	c.Save("keyboard_name");
	c.Tap(ButtonStart);
	Check(c.settings.name == "Qw", "the keyboard changes it");
	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	Check(!c.settings.joinMessage, "the message about the PS2 can be switched off");
	c.Save("title_online_page");
	c.Tap(ButtonDown, 3);
	c.Tap(ButtonLeft);
	Check(c.settings.nameTags == ps2::Settings::NamesOff, "name tags can be switched off");
	c.Tap(ButtonRight);
	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	Check(c.saves == 1 && c.settings.nameTags == ps2::Settings::NamesOn, "the settings can be saved");
	c.Save("title_message");
	c.Tap(ButtonCross);
	c.Tap(ButtonCircle);
	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	c.Save("credits");
	c.Tap(ButtonCircle);

	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	Check(c.network.state == Network::State::Starting, "the server list turns the network on");
	c.Save("servers_starting");
	c.network.state = Network::State::NoAdapter;
	c.Save("servers_no_adapter");
	c.network.fault = Network::Fault::Silent;
	c.Save("servers_adapter_silent");
	c.network.fault = Network::Fault::NoPort;
	c.Save("servers_adapter_no_port");
	c.network.fault = Network::Fault::Driver;
	c.Save("servers_adapter_driver");
	c.Idle(0.1f);
	Check(c.network.retries > 0, "and keeps looking for an adapter");
	c.network.state = Network::State::NoAddress;
	c.Save("servers_no_address");
	c.network.state = Network::State::Ready;
	c.network.busy = true;
	c.Idle(0.1f);
	c.Save("servers_lookup");
	c.Tap(ButtonCircle);
	c.Tap(ButtonCross);
	Check(c.network.fetches == 2, "leaving the server list and coming back asks for it again");
	c.network.busy = false;
	c.network.problem = "no name server answers (4 asked, 0 do not know it)";
	c.Tap(ButtonTriangle);
	c.Save("servers_failed");
	const int fetches = c.network.fetches;
	c.Idle(5.5f);
	Check(c.network.fetches == fetches + 3, "a list that did not arrive is asked for again");
	c.network.problem.clear();
	c.Tap(ButtonTriangle);
	c.Idle(0.2f);
	c.Save("servers");
	c.network.problem = "the connection ended after 4000 of 9000 bytes";
	c.Tap(ButtonTriangle);
	c.Save("servers_old_list");
	c.network.problem.clear();
	c.Tap(ButtonTriangle);
	c.Tap(ButtonDown, 20);
	c.Save("servers_down");
	c.Tap(ButtonSelect);
	c.settings.wideScreen = true;
	c.Save("servers_ping");
	c.settings.wideScreen = false;
	c.Tap(ButtonSquare);
	for (int i = 0; i < 3; i++)
		c.Tap(ButtonCross);
	c.Save("keyboard_address");
	c.Tap(ButtonStart);
	c.Idle(0.1f);
	c.Save("servers_not_found");
	Check(c.network.resolved == "qqq" && !c.app->GetGame(), "an unknown address does no harm");
	c.settings.address = "aos://localhost:1234";
	c.Tap(ButtonCircle);

	c.Tap(ButtonDown);
	c.Tap(ButtonCross);
	Check(c.app->GetGame() != nullptr, "the main menu starts a game offline");
	c.Idle(1.f);
	c.Save("title_offline");
	c.Tap(ButtonStart);
	c.Tap(ButtonUp);
	c.Tap(ButtonCross);
	c.Idle(1.f);
	Check(!c.app->GetGame(), "and the game's menu goes back to it");
	c.Save("title_again");

	// --- other languages, whose words are longer ------------------------------------------
	for (int language = Spanish; language < NumLanguages; language++) {
		const std::string suffix = language == Spanish ? "_es" : "_pt";
		Console other(vxl, assets, gfx, out);
		other.settings.language = language;
		const auto save = [&](const char *name) { other.Save((name + suffix).c_str()); };
		other.Idle(1.f);
		save("title");
		other.Tap(ButtonCross);
		save("servers_starting");
		other.network.state = Network::State::NoAdapter;
		other.network.fault = Network::Fault::Silent;
		save("servers_adapter_silent");
		other.network.state = Network::State::NoAddress;
		save("servers_no_address");
		other.network.state = Network::State::Ready;
		other.network.problem = "does not answer";
		other.Idle(0.5f);
		save("servers_failed");
		other.network.problem.clear();
		other.network.down = {"services.buildandshoot.com"};
		other.Tap(ButtonTriangle);
		other.Idle(0.5f);
		save("servers");
		other.Tap(ButtonSquare);
		save("keyboard");
		other.Tap(ButtonStart);
		other.Tap(ButtonCircle);
		other.Tap(ButtonDown, 2);
		other.Tap(ButtonCross);
		save("controls");
		other.Tap(ButtonCircle);
		other.Tap(ButtonDown);
		other.Tap(ButtonCross);
		save("settings_controls");
		other.Tap(ButtonR1);
		save("settings_graphics");
		other.Tap(ButtonCross);
		save("settings_confirm");
		other.Tap(ButtonCircle);
		other.Tap(ButtonR1);
		save("settings_online");
		other.Tap(ButtonCircle);
		other.Tap(ButtonUp, 2);
		other.Tap(ButtonCross);
		other.Idle(1.f);
		save("game");
		other.Tap(ButtonStart);
		save("menu");
		other.Tap(ButtonStart);
		other.Tap(ButtonUp);
		save("map");
		other.Tap(ButtonUp);
		other.Tap(ButtonSelect);
		save("help");
		other.Tap(ButtonSelect);
		other.app->GetGame()->GetPlayer().SetHP(0, HurtTypeWeapon,
		                                        spades::MakeVector3(0, 0, 0));
		other.app->GetGame()->GetPlayer().KilledBy(KillTypeFall,
		                                           other.app->GetGame()->GetPlayer(), 5);
		other.Idle(0.5f);
		save("dead");
	}
	SetLanguage(English);
	Check(PlainText("a\xc3\xa9\xc4\x80\xf0\x9f\x98\x80!\xa0") == "a\xc3\xa9??!",
	      "letters that the font does not have become question marks");
	Check(FitText("\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9", 40.f).find("\xc3.") ==
	        std::string::npos,
	      "no letter is cut in half");

	// --- what is kept -----------------------------------------------------------------
	Check(c.cardWrites == 1, "leaving the server list keeps it on the memory card");
	{
		Console again(vxl, assets, gfx, out, c.card);
		again.Idle(1.f);
		again.Tap(ButtonCross);
		again.Save("servers_remembered");
		again.network.state = Network::State::NoAddress;
		again.Idle(9.f);
		again.Save("servers_remembered_trouble");
		again.network.state = Network::State::Ready;
		again.network.busy = true;
		again.Idle(0.1f);
		again.Save("servers_remembered_asking");
		again.network.busy = false;
	}
	Settings kept, read;
	kept.lookSpeed = 9;
	kept.invertLook = true;
	kept.video = Settings::Video::Progressive720;
	kept.nextGun = 2;
	kept.name = "A name";
	kept.joinMessage = false;
	kept.address = "example.org:32887";
	const std::string text = WriteSettings(kept);
	ReadSettings(text.data(), text.size(), read);
	Check(read.lookSpeed == 9 && read.invertLook && read.video == kept.video && read.nextGun == 2 &&
	        read.name == kept.name && !read.joinMessage && read.address == kept.address,
	      "settings come back as they were saved");
	Settings broken;
	const std::string bad = "look_speed 4000\nvideo -3\ngun x\nname \n\n\xff\xfe nonsense";
	ReadSettings(bad.data(), bad.size(), broken);
	Check(broken.lookSpeed >= 1 && broken.lookSpeed <= Settings::MaxSpeed &&
	        static_cast<int>(broken.video) >= 0 && broken.nextGun == 0 && !broken.name.empty(),
	      "a broken file does no harm");

	unsigned char n[3][4];
	const char *const good = "192.168.0.10 255.255.255.0 192.168.0.1\r\n";
	Check(ParseIpConfig(good, std::strlen(good), n) && n[0][3] == 10 && n[1][3] == 0 && n[2][3] == 1,
	      "uLaunchELF's network settings are understood");
	Check(!ParseIpConfig("192.168.0.300 1", 15, n) && !ParseIpConfig("", 0, n),
	      "and wrong ones are not");
	Check(ParseServerList("<html>").empty() && ParseServerList("{}").empty(),
	      "a server list can be nonsense");
}

void CheckAppOnline(const std::vector<unsigned char> &vxl, const Assets &assets, HostGfx &gfx,
                    const std::string &out) {
	Console c(vxl, assets, gfx, out);
	c.network.state = Network::State::Ready;
	c.settings.joinMessage = false;
	c.Idle(0.1f);
	c.Tap(ButtonCross);
	c.Idle(0.1f);
	c.Tap(ButtonCross);
	Check(c.app->GetGame() != nullptr, "the list joins a server");
	Check(!c.card.empty(), "and is on the memory card before that");
	if (!c.app->GetGame()) {
		c.Save("app_not_joined");
		return;
	}
	for (int i = 0; i < 100 && c.app->GetGame() && !c.app->GetGame()->HasWorld(); i++)
		c.Idle(0.1f, true);
	c.Idle(0.5f, true);
	c.Tap(ButtonCross);
	c.Idle(1.f, true);
	c.Save("app_online");
	Check(c.app->GetGame() && c.app->GetGame()->HasWorld() &&
	        c.app->GetGame()->GetWorld().GetLocalPlayer(),
	      "and gets into a team");
	c.Tap(ButtonStart);
	c.Tap(ButtonUp);
	c.Tap(ButtonCross);
	Check(!c.app->GetGame(), "the menu leaves the server");
	c.Save("app_left");

	// a server that is not there
	c.settings.address = "localhost:32999";
	c.Tap(ButtonSquare);
	c.Tap(ButtonStart);
	c.Idle(0.1f);
	Check(c.app->GetGame() != nullptr, "a typed name is found");
	c.Save("app_connecting");
	c.Tap(ButtonCircle);
	Check(!c.app->GetGame(), "circle stops waiting for a server");
}

#ifdef OPENSPADES_WEBRTC
void CheckRoom(const std::vector<unsigned char> &vxl, const Assets &assets, HostGfx &gfx,
               const std::string &out, const std::string &code) {
	Console c(vxl, assets, gfx, out);
	c.network.state = Network::State::Ready;
	c.Idle(0.1f);
	c.Tap(ButtonCross);
	const auto join = [&](const std::string &text) {
		c.settings.address = text;
		c.Tap(ButtonSquare);
		c.Tap(ButtonStart);
		c.Idle(0.1f);
	};
	const auto wait = [&](float seconds) {
		for (float t = 0.f; t < seconds && c.app->GetGame() && !c.app->GetGame()->HasWorld(); t += 0.1f)
			c.Idle(0.1f, true);
		return c.app->GetGame() && c.app->GetGame()->HasWorld();
	};
	join(code.substr(0, code.find(' ')) + " not this");
	Check(c.app->GetGame() != nullptr, "a code is as good as an address");
	c.Save("room_connecting");
	Check(!wait(45.f) && !c.app->GetGame(), "the wrong password ends that");
	c.Save("room_wrong");
	c.Tap(ButtonCross);

	join(code);
	Check(wait(45.f), "the map arrives from the room");
	if (!c.app->GetGame()) {
		c.Save("room_not_joined");
		return;
	}
	c.Idle(0.5f, true);
	c.Tap(ButtonCross);
	c.Idle(2.f, true);
	c.Save("room_joined");
	Check(c.app->GetGame() && c.app->GetGame()->HasWorld() &&
	        c.app->GetGame()->GetWorld().GetLocalPlayer(),
	      "and the player gets into a team");
	c.Tap(ButtonStart);
	c.Tap(ButtonUp);
	c.Tap(ButtonCross);
	Check(!c.app->GetGame(), "the menu leaves the room");

	join(code);
	Check(wait(45.f), "one can come back at once");
}
#endif
