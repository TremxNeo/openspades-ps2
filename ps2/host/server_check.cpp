// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What was said, and what a server can switch on, without a server.

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameProperties.h>

#include "../src/messages.h"
#include "../src/online_screens.h"
#include "../src/team_marks.h"
#include "../src/world_view.h"
#include "check.h"

using namespace ps2;
using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Player;
using spades::client::Teamplay;
using spades::client::World;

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

	float FromBits(uint32_t bits) {
		float v;
		std::memcpy(&v, &bits, 4);
		return v;
	}
	const float Endless = FromBits(0x7f800000U), NotANumber = FromBits(0x7fc00000U);

	Teamplay::Mark MakeMark(int player, float seconds, int surfaces, int flags = 0,
	                        const char *reason = "") {
		return {player, Teamplay::Duration(seconds), static_cast<uint8_t>(surfaces),
		        static_cast<uint8_t>(flags), IntVector3(255, 40, 40), reason};
	}
	Teamplay::Ping MakePing(int player, Vector3 at, float seconds, int surfaces,
	                        const char *reason = "") {
		return {player, at, Teamplay::Duration(seconds), static_cast<uint8_t>(surfaces),
		        IntVector3(255, 200, 40), reason};
	}

	void CheckTeamplay() {
		using Duration = Teamplay::Duration;
		Check(!Duration(-1.f).valid && !Duration(NotANumber).valid && !Duration(-Endless).valid &&
		        Duration(0.f).Removes() && Duration(-0.f).Removes() && Duration(Endless).endless &&
		        !Duration(Endless).Removes() && Duration(1.5f).valid && Duration(1.5f).seconds == 1.5f,
		      "how long something lasts");
		Check(Teamplay::IsValidPosition(MakeVector3(1.f, 511.f, -3.f)) &&
		        !Teamplay::IsValidPosition(MakeVector3(1.f, NotANumber, 3.f)) &&
		        !Teamplay::IsValidPosition(MakeVector3(-1.f, 5.f, 3.f)) &&
		        !Teamplay::IsValidPosition(MakeVector3(1.f, 5.f, Endless)),
		      "only places on the map can have a ping");
		Check(Teamplay::SanitizeReason("  Look\r\nhere\x01 \xff\xc3\xa9\xc3 ") == "Look  here \xc3\xa9" &&
		        Teamplay::SanitizeReason(std::string(63, 'x') + "\xc3\xa9") == std::string(63, 'x') &&
		        Teamplay::SanitizeReason(" \n ").empty(),
		      "what somebody writes becomes one short line");

		Teamplay state;
		const auto bearing = [&](float x, float y) {
			return static_cast<int>(state.GetBearing(x, y) + .5f);
		};
		Check(bearing(0.f, -1.f) == 0 && bearing(1.f, 0.f) == 90 && bearing(0.f, 5.f) == 180 &&
		        bearing(-1.f, 0.f) == 270 && bearing(1.f, -1.f) == 45,
		      "the compass turns clockwise from the top of the map");
		state.ApplyConfig(0xff, 1e30f, 0.f);
		const bool turned = bearing(1.f, 0.f) == 0 && bearing(0.f, 1.f) == 90;
		state.ApplyConfig(4, Endless, 1.f);
		Check(turned && bearing(0.f, -1.f) == 0 && !state.CanSendPing() && !state.CanShowTeam() &&
		        state.CanShowCompass(),
		      "or from where the server has its north");

		state.SetPing(MakePing(255, MakeVector3(1, 1, 1), 2.f, 0));
		state.SetPing(MakePing(3, MakeVector3(1, 1, 1), 2.f, 2));
		state.SetPing(MakePing(3, MakeVector3(2, 1, 1), 4.f, 0xf9));
		state.SetMark(MakeMark(3, Endless, 1, Teamplay::MarkFlagClearOnRespawn));
		state.SetMark(MakeMark(4, Endless, 1));
		Check(state.GetPings().size() == 2 && state.GetPings()[0].surfaces == 3 &&
		        state.GetPings()[1].surfaces == 1 && state.GetPings()[1].position.x == 2.f,
		      "a player's next ping takes the place of the last one");
		state.Update(1.7f);
		const float faded = state.GetPings()[0].GetOpacity();
		state.Update(1.f);
		Check(faded > .3f && faded < .5f && state.GetPings().size() == 1 &&
		        state.GetMarks().size() == 2,
		      "they fade, but a mark can stay");
		state.PlayerSpawned(3);
		state.PlayerSpawned(4);
		const bool one = !state.FindMark(3) && state.FindMark(4);
		state.SetMark(MakeMark(4, 0.f, 1));
		state.PlayerLeft(3);
		Check(one && state.GetMarks().empty() && state.GetPings().empty(),
		      "and all of them end when the server says so");
	}

	/** An enemy behind a wall, two of one's own team, and a few places. */
	void CheckMarks(HostGfx &gfx, const Assets &assets, const std::string &out) {
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++) {
				const bool wall = x == 110 && y >= 90 && y < 104;
				for (int z = 0; z < 64; z++)
					map->Set(x, y, z, z >= (wall ? 50 : 58), 0x507080 | (100U << 24), true);
			}
		World world(std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075));
		world.SetMap(map);
		world.GetTeam(0).color = IntVector3(0, 0, 255);
		world.GetTeam(1).color = IntVector3(0, 255, 0);
		const auto put = [&](int id, int team, Vector3 at, Vector3 front, const char *name) {
			world.GetPlayerPersistent(id).name = name;
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(world, id, RIFLE_WEAPON, team, at,
			                                                       IntVector3(120, 80, 60))));
			world.GetPlayer(id)->SetPosition(at);
			world.GetPlayer(id)->SetOrientation(front.Normalize());
		};
		put(0, 0, MakeVector3(92.f, 99.f, 55.7f), MakeVector3(1, 0, 0), "Me");
		put(1, 0, MakeVector3(106.f, 91.f, 55.7f), MakeVector3(0, 1, 0), "Close by");
		put(2, 0, MakeVector3(150.f, 110.f, 55.7f), MakeVector3(0, 1, 0), "Far away");
		put(3, 1, MakeVector3(114.f, 98.f, 55.7f), MakeVector3(-1, 1, 0), "Enemy");
		put(4, 1, MakeVector3(114.f, 101.f, 55.7f), MakeVector3(-1, 1, 0), "Nobody sees me");
		world.SetLocalPlayerIndex(0);

		SurfaceMap surface(*map, IntVector3(128, 180, 230));
		WorldView view(*map, surface);
		Atmosphere air;
		air.Set(Atmosphere::Style(), IntVector3(128, 180, 230), 128);
		view.SetAtmosphere(air);
		const Camera cam = Camera::Look(MakeVector3(92.f, 99.f, 55.f), MakeVector3(1.f, 0.f, 0.f),
		                                0.6745f, 4.f / 3.f);
		for (int i = 0; i < 200; i++)
			view.Prepare(cam, 128.f, 0.f);
		Bodies bodies(assets);
		TeamMarks marks;
		std::vector<uint32_t> last;
		int tags = Settings::NamesOn;
		// how many pixels are other ones than in the picture before
		const auto shot = [&](const char *name) {
			gfx.Clear();
			gfx.Scene(view.GetScene(), Solids());
			const TeamMarks::Viewer viewer = {world, &*world.GetPlayer(0), cam,
			                                  MakeVector3(92.f, 99.f, 55.f), true, tags, 0.f, false};
			marks.DrawBodies(gfx, viewer, bodies, air);
			marks.Draw(gfx, viewer);
			if (name)
				gfx.Save(out + "/" + name + ".ppm");
			std::vector<uint32_t> picture;
			for (int i = 0; i < HostGfx::Width * HostGfx::Height; i++)
				picture.push_back(gfx.At(i % HostGfx::Width, i / HostGfx::Width) & 0xffffff);
			int changed = 0;
			for (std::size_t i = 0; i < last.size(); i++)
				changed += picture[i] != last[i];
			last = picture;
			return changed;
		};
		tags = Settings::NamesOff;
		shot(nullptr);
		marks.state.ApplyConfig(Teamplay::FeatureTeamESP, 0.f, -1.f);
		const int noTags = shot(nullptr);
		tags = Settings::ArrowsOnly;
		const int arrows = shot("marks_arrows");
		tags = Settings::NamesOn;
		const int names = shot(nullptr);
		tags = Settings::NamesOff;
		shot(nullptr);
		tags = Settings::NamesOn;
		const int team = shot(nullptr);
		std::printf("     name tags change %d pixels when off, %d with arrows, %d more with names\n", noTags,
		            arrows, names);
		Check(noTags == 0 && arrows > 20 && names > 100, "names above the team can be switched off");
		marks.state.ApplyConfig(Teamplay::FeatureTeamESP | Teamplay::FeatureCompassHud, 0.f, -1.f);
		const int compass = shot(nullptr);
		marks.state.SetMark(MakeMark(3, Endless, 1, 0));
		const int body = shot("marks_outline");
		marks.state.SetMark(MakeMark(3, Endless, 5, 2, "The leader"));
		const int name = shot(nullptr);
		marks.state.SetPing(MakePing(1, MakeVector3(110.f, 95.f, 53.f), Endless, 7, "Dig here"));
		marks.state.SetPing(MakePing(255, MakeVector3(20.f, 99.f, 53.f), Endless, 1, "Behind you"));
		marks.Update(1.2f);
		marks.state.SetMark(MakeMark(0, Endless, 0, 0, "bounty"));
		const int pings = shot("marks_all");
		std::printf("     pixels: team %d, compass %d, body %d, name %d, pings %d\n", team, compass,
		            body, name, pings);
		Check(team > 100 && team < 3000 && compass > 1000 && body > 200 && body < 3000 && name > 200 &&
		        pings > 500,
		      "everything shows that a server allows");
		std::vector<MapMark> onMap;
		marks.AddTo(onMap, {world, &*world.GetPlayer(0), cam, MakeVector3(92.f, 99.f, 55.f), true,
		                    Settings::NamesOn, 0.f, false});
		Check(onMap.size() == 1 && onMap[0].age > 1.f, "the map has only what is meant for it");
	}
} // namespace

void CheckServerParts(HostGfx &gfx, const Assets &assets, const std::string &out) {
	CheckChatLog(gfx, out);
	CheckTeamplay();
	CheckMarks(gfx, assets, out);
}
