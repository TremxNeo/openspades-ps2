// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Two players join a server and play with each other. For a private test server
// only: `ps2/build/host <map.vxl> <assets.bin> <out-dir> <address>`.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include <unistd.h>

#include <Client/CTFGameMode.h>
#include <Client/GameMap.h>
#include <Client/IGameMode.h>
#include <Client/Player.h>
#include <Client/Weapon.h>

#include "../src/online_game.h"
#include "check.h"

using namespace ps2;
using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::Player;

namespace {
	struct Person {
		LogAudio audio;
		Settings settings;
		std::unique_ptr<Game> game;
		PadState pad;

		bool IsIn() { return game->HasWorld() && game->GetWorld().GetLocalPlayer(); }
		Player &P() { return game->GetPlayer(); }
		void Face(Vector3 target) {
			const Vector3 way = target - P().GetEye();
			const Vector3 front = P().GetFront();
			auto wrap = [](float a) { return std::remainder(a, 2.f * float(M_PI)); };
			const float yaw = wrap(std::atan2(way.y, way.x) - std::atan2(front.y, front.x));
			const float pitch = std::atan2(way.z, std::hypot(way.x, way.y)) - std::asin(front.z);
			// the stick is not linear, so go step by step
			auto push = [](float v) {
				return std::fabs(v) < 0.002f ? 0.f
				                             : std::copysign(std::min(std::fabs(v) * 3.f + 0.22f, 1.f), v);
			};
			pad.rx = push(yaw);
			pad.ry = push(pitch);
		}
	};
} // namespace

int CheckOnline(const char *address, const Assets &assets, HostGfx &gfx, const std::string &out) {
	Person a, b;
	auto start = [&](Person &p, const char *name) {
		p.settings.name = name;
		p.game.reset(new OnlineGame(
		  spades::ServerAddress(address, spades::ProtocolVersion::v075), "Test server", p.settings,
		  assets, p.audio, [&] {
			  gfx.Clear();
			  p.game->Render(gfx);
		  }));
	};
	auto step = [&] {
		for (Person *p : {&a, &b})
			if (p->game)
				p->game->Update(1.f / 60.f, p->pad);
		usleep(1000000 / 60);
	};
	auto wait = [&](float seconds, const std::function<bool()> &done) {
		for (int i = 0; i < static_cast<int>(seconds * 60.f); i++) {
			if (done())
				return true;
			step();
		}
		return done();
	};
	auto idle = [&](float seconds) { wait(seconds, [] { return false; }); };
	auto tap = [&](Person &p, uint32_t button) {
		p.pad.buttons = button;
		idle(0.05f);
		p.pad.buttons = 0;
		idle(0.05f);
	};
	auto save = [&](Person &p, const char *name) {
		gfx.Clear();
		p.game->Render(gfx);
		gfx.Save(out + "/" + name + ".ppm");
	};

	a.settings.nextGun = 1;
	start(a, "Tester A");
	save(a, "online_connecting");
	Check(wait(15.f, [&] { return a.game->HasWorld(); }), "the map arrives");
	if (!a.game->HasWorld()) {
		std::printf("     %s\n", a.game->GetEndReason().c_str());
		return failures;
	}
	idle(0.2f);
	save(a, "online_team");
	tap(a, ButtonCross);
	Check(wait(5.f, [&] { return a.IsIn() && a.P().IsAlive(); }), "cross joins the first team");
	Check(a.P().GetTeamId() == 0 && a.P().GetWeaponType() == SMG_WEAPON, "with the chosen gun");

	start(b, "Tester B");
	wait(15.f, [&] { return b.game->HasWorld(); });
	idle(0.2f);
	tap(b, ButtonDown);
	tap(b, ButtonCross);
	Check(wait(5.f, [&] { return b.IsIn() && b.P().IsAlive(); }), "the other joins the second team");
	if (!a.IsIn() || !b.IsIn())
		return failures;
	idle(1.f);
	save(a, "online_joined");
	Check(b.P().GetTeamId() == 1, "which is not the same");

	// --- meet ---------------------------------------------------------------------------
	const auto &map = a.game->GetWorld().GetMap();
	auto standAt = [&](Person &p, float x, float y) {
		int z = 0;
		while (z < 62 && !map->IsSolid((int)x, (int)y, z))
			z++;
		p.P().SetPosition(MakeVector3(x, y, z - 2.4f));
	};
	// somewhere flat
	int px = 200, py = 200;
	auto top = [&](int x, int y) {
		int z = 0;
		while (z < 63 && !map->IsSolid(x, y, z))
			z++;
		return z;
	};
	for (int tries = 0; tries < 200000; tries++) {
		px = 60 + std::rand() % 390;
		py = 60 + std::rand() % 390;
		int low = 0, high = 63;
		for (int x = -3; x <= 14; x++)
			for (int y = -3; y <= 3; y++) {
				low = std::max(low, top(px + x, py + y));
				high = std::min(high, top(px + x, py + y));
			}
		if (low == high && low < 62)
			break;
	}
	standAt(a, px + 0.5f, py + 0.5f);
	standAt(b, px + 9.5f, py + 0.5f);
	idle(2.5f);
	auto seen = [&](Person &who, Person &whom) -> Player & {
		return who.game->GetWorld().GetPlayer(whom.P().GetId()).value();
	};
	const float apart = (seen(a, b).GetPosition() - b.P().GetPosition()).GetLength();
	std::printf("     B is %.2f blocks from where A sees them\n", apart);
	Check(apart < 1.f, "players see each other where they are");
	auto aim = [&](Person &p, const std::function<Vector3()> &target, float seconds) {
		wait(seconds, [&] {
			p.Face(target());
			return p.pad.rx == 0.f && p.pad.ry == 0.f;
		});
		p.pad.rx = p.pad.ry = 0.f;
	};
	aim(a, [&] { return seen(a, b).GetEye(); }, 4.f);
	aim(b, [&] { return seen(b, a).GetEye(); }, 4.f);
	idle(0.5f);
	save(a, "online_facing");
	{
		// how much of a jump there is from one picture to the next, beside the walking
		Vector3 last[2][2];
		float jump[2] = {0.f, 0.f};
		int frames = 0;
		auto watch = [&](float seconds) {
			wait(seconds, [&] {
				const Vector3 now[2] = {seen(a, b).GetPosition(), seen(a, b).GetEye()};
				for (int i = 0; i < 2; i++) {
					if (frames > 1)
						jump[i] = std::max(jump[i], (now[i] - last[i][0] * 2.f + last[i][1]).GetLength());
					last[i][1] = last[i][0];
					last[i][0] = now[i];
				}
				frames++;
				return false;
			});
		};
		b.pad.lx = 1.f;
		watch(0.4f);
		save(a, "online_walking");
		b.pad.lx = -1.f;
		watch(0.4f);
		b.pad.lx = 0.f;
		watch(0.4f);
		std::printf("     the server moves B by up to %.2f blocks at once, shown are %.2f\n", jump[0],
		            jump[1]);
		Check(jump[1] < jump[0] * 0.6f + 0.02f, "a player who walks does not jump");
	}
	tap(b, ButtonCircle);
	idle(0.4f);
	save(a, "online_crouching");
	tap(b, ButtonCircle);

	// --- build and dig --------------------------------------------------------------------
	a.audio.log.clear();
	for (int i = 0; i < 4 && b.P().GetTool() != Player::ToolBlock; i++)
		tap(b, ButtonR1);
	idle(0.8f);
	aim(b, [&] { return b.P().GetPosition() + MakeVector3(-1.9f, 0.f, 2.2f); }, 4.f);
	idle(0.2f);
	const IntVector3 place = b.P().GetBlockCursorPos();
	const bool ready = b.P().IsBlockCursorActive() && !map->IsSolid(place.x, place.y, place.z);
	save(b, "online_block");
	b.pad.buttons = ButtonL2;
	idle(0.1f);
	b.pad.buttons = 0;
	idle(0.7f);
	save(a, "online_built");
	Check(ready && map->IsSolid(place.x, place.y, place.z), "A sees the block that B has placed");
	Check(a.audio.Has(SoundId::Build), "and hears it");
	const Vector3 block = MakeVector3(place) + .5f;
	for (int i = 0; i < 4 && b.P().GetTool() != Player::ToolSpade; i++)
		tap(b, ButtonR1);
	aim(b, [&] { return block; }, 4.f);
	b.pad.buttons = ButtonR2;
	wait(4.f, [&] { return !map->IsSolid(place.x, place.y, place.z); });
	b.pad.buttons = 0;
	Check(!map->IsSolid(place.x, place.y, place.z), "and that B has dug it away");
	const IntVector3 colorBefore = seen(a, b).GetBlockColor();
	aim(b, [&] { return b.P().GetPosition() + MakeVector3(-1.9f, 0.f, 2.6f); }, 4.f);
	tap(b, ButtonDown);
	idle(0.4f);
	Check(b.P().GetTool() == Player::ToolSpade && !(seen(a, b).GetBlockColor() == colorBefore) &&
	        seen(a, b).GetBlockColor() == b.P().GetBlockColor(),
	      "the server hears of down with a spade in one's hands");
	b.pad.buttons = ButtonSelect;
	idle(0.1f);
	b.pad.buttons |= ButtonR1;
	Check(wait(1.f, [&] { return seen(a, b).GetInput().sneak; }), "and of Select + R1");
	b.pad.buttons = 0;
	idle(0.1f);

	// --- talk -------------------------------------------------------------------------------
	tap(b, ButtonSelect);
	save(b, "online_scores");
	tap(b, ButtonSquare);
	tap(b, ButtonSelect);
	tap(b, ButtonDown);
	save(b, "online_phrases");
	tap(b, ButtonCross);
	save(b, "online_keyboard");
	tap(b, ButtonStart);
	idle(0.5f);
	Check(a.audio.Has(SoundId::Chat), "chat arrives");
	tap(b, ButtonCircle);
	save(a, "online_chat");

	aim(b, [&] { return seen(b, a).GetEye(); }, 4.f);
	a.audio.log.clear();
	save(b, "online_aiming"); // the menu is about what the last picture showed
	b.pad.buttons = ButtonR3;
	idle(0.2f);
	b.pad.rx = 0.9f;
	idle(0.2f);
	save(b, "online_pie");
	const float turned = b.P().GetFront().x;
	b.pad.buttons = 0;
	idle(0.2f);
	Check(std::fabs(b.P().GetFront().x - turned) < 1e-4f, "the stick was for the menu");
	b.pad.rx = 0.f;
	idle(0.4f);
	Check(a.audio.Has(SoundId::Chat), "and so an enemy gets to hear something");
	b.pad.rx = 0.9f;
	idle(0.2f);
	b.pad = PadState();
	Check(std::fabs(b.P().GetFront().x - turned) > 1e-2f, "after that, it turns the view again");

	// --- fight -------------------------------------------------------------------------------
	for (int i = 0; i < 4 && a.P().GetTool() != Player::ToolWeapon; i++)
		tap(a, ButtonR1);
	a.audio.log.clear();
	b.audio.log.clear();
	aim(a, [&] { return seen(a, b).GetEye(); }, 4.f);
	a.pad.buttons = ButtonR2;
	for (int i = 0; i < 20; i++) {
		a.Face(seen(a, b).GetEye());
		step();
	}
	save(a, "online_shooting");
	save(b, "online_shot_at");
	const int hurt = b.P().GetHealth();
	std::printf("     B's health: %d\n", hurt);
	Check(hurt < 100, "shots hurt");
	Check(b.audio.Has(SoundId::SmgFire1, SoundId::SmgFire4), "B hears them");
	wait(5.f, [&] {
		a.Face(seen(a, b).GetEye());
		return !b.P().IsAlive();
	});
	a.pad = PadState();
	Check(!b.P().IsAlive(), "and kill");
	idle(0.6f);
	save(a, "online_killed");
	save(b, "online_dead");
	Check(a.game->GetWorld().GetPlayerPersistent(a.P().GetId()).kills > 0, "which counts");
	tap(b, ButtonRight);
	Check(wait(20.f, [&] { return b.P().IsAlive(); }), "B comes back");
	Check(b.P().GetWeaponType() == SMG_WEAPON, "with the gun chosen in the meantime");
	const int stock = a.P().GetWeapon().GetStock();
	tap(a, ButtonSquare);
	Check(wait(5.f, [&] {
		      return a.P().GetWeapon().GetStock() < stock && !a.P().IsAwaitingReloadCompletion();
	      }),
	      "the server reloads the gun");

	// --- the intel, if there is one -------------------------------------------------------------
	auto mode = a.game->GetWorld().GetMode();
	if (mode && mode->ModeType() == spades::client::IGameMode::m_CTF) {
		auto &ctf = static_cast<spades::client::CTFGameMode &>(*mode);
		const Vector3 flag = ctf.GetTeam(1).flagPos;
		standAt(a, flag.x + 5.f, flag.y);
		idle(0.5f);
		aim(a, [&] { return flag; }, 4.f);
		idle(0.3f);
		save(a, "online_intel");
		// in the middle of the block, or a higher one next to it keeps the player too far up
		standAt(a, flag.x + 0.5f, flag.y + 0.5f);
		Check(wait(4.f, [&] { return ctf.GetTeam(0).hasIntel; }), "the intel can be taken");
		standAt(b, a.P().GetPosition().x - 4.f, a.P().GetPosition().y);
		idle(1.2f);
		aim(b, [&] { return seen(b, a).GetEye(); }, 4.f);
		aim(a, [&] { return a.P().GetEye() + MakeVector3(5.f, 0.f, 0.f); }, 4.f);
		idle(0.3f);
		save(b, "online_carrier");
		const Vector3 base = ctf.GetTeam(0).basePos;
		const int score = ctf.GetTeam(0).score;
		standAt(a, base.x + 6.f, base.y);
		idle(0.5f);
		aim(a, [&] { return base; }, 4.f);
		save(a, "online_base");
		standAt(a, base.x + 0.5f, base.y + 0.5f);
		Check(wait(4.f, [&] { return ctf.GetTeam(0).score == score + 1; }), "and brought home");
		idle(0.3f);
		save(a, "online_captured");
	}
	tap(a, ButtonUp);
	save(a, "online_map");
	tap(a, ButtonUp);

	// --- watch ----------------------------------------------------------------------------------
	tap(a, ButtonStart);
	tap(a, ButtonDown);
	save(a, "online_menu");
	tap(a, ButtonCross);
	tap(a, ButtonUp);
	tap(a, ButtonCross);
	Check(wait(8.f, [&] { return a.IsIn() && a.P().IsSpectator(); }), "A becomes a spectator");
	idle(0.5f);
	save(a, "online_free");
	const Vector3 bPlace = b.P().GetPosition();
	tap(a, ButtonR1);
	idle(0.5f);
	save(a, "online_watching");
	(void)bPlace;

	b.game.reset();
	idle(1.f);
	Check(!a.game->GetWorld().GetPlayer(1) || !a.game->GetWorld().GetPlayer(0),
	      "B leaves, and A hears about it");
	save(a, "online_left");
	a.game.reset();
	return failures;
}

/** For a server with exttest.py, see there for what it sends. */
int CheckExtensions(const char *address, const Assets &assets, HostGfx &gfx,
                    const std::string &out) {
	Person a, b;
	const auto start = [&](Person &p, const char *name) {
		p.settings.name = name;
		p.game.reset(new OnlineGame(
		  spades::ServerAddress(address, spades::ProtocolVersion::v075), "Test server", p.settings,
		  assets, p.audio, [] {}));
	};
	const auto wait = [&](float seconds, const std::function<bool()> &done) {
		for (int i = 0; i < static_cast<int>(seconds * 60.f) && !done(); i++) {
			for (Person *p : {&a, &b})
				if (p->game)
					p->game->Update(1.f / 60.f, p->pad);
			usleep(1000000 / 60);
		}
		return done();
	};
	const auto join = [&](Person &p) {
		wait(15.f, [&] { return p.game->HasWorld(); });
		wait(0.3f, [] { return false; });
		p.pad.buttons = ButtonCross;
		wait(0.05f, [] { return false; });
		p.pad.buttons = 0;
		return wait(5.f, [&] { return p.IsIn() && p.P().IsAlive(); });
	};
	start(b, "Somebody");
	Check(join(b), "one player joins");
	if (b.IsIn()) {
		// A server can give somebody a new life without killing them first, and then says
		// nothing about their light. exttest.py does that when it goes on for the second time.
		for (int i = 0; i < 3; i++) {
			b.pad.buttons = ButtonRight;
			wait(0.02f, [] { return false; });
			b.pad.buttons = 0;
			wait(0.2f, [] { return false; });
		}
		Check(b.game->HasFlashlight(), "the light is on");
		Check(wait(3.f, [&] { return !b.game->HasFlashlight(); }) &&
		        b.game->GetFlashlights().CountLit() == 0 && b.P().IsAlive(),
		      "and off with a new life");
	}
	start(a, "Extensions");
	Check(join(a), "and the one who gets everything");
	if (!a.IsIn() || !b.IsIn())
		return failures;
	Check(a.game->GetFlashlights().GetBeam(31).reach == 11,
	      "a beam that the server sent before the map is kept");

	const auto tap = [&](Person &p, uint32_t button) {
		p.pad.buttons = button;
		wait(0.02f, [] { return false; });
		p.pad.buttons = 0;
	};
	const auto count = [](const Person &p) { return p.game->GetFlashlights().CountLit(); };
	tap(a, ButtonRight);
	Check(!a.game->HasFlashlight() && count(b) == 0, "the server decides about flashlights");
	Check(wait(1.f, [&] { return a.game->HasFlashlight() && count(b) == 1; }),
	      "it switches one on, and others see it");
	wait(0.1f, [] { return false; });
	tap(a, ButtonRight);
	Check(wait(1.f, [&] { return !a.game->HasFlashlight() && count(b) == 0; }), "and off");

	Check(a.game->IsNight() && b.game->IsNight(), "the server has said that it is night");

	b.P().SetPosition(a.P().GetPosition() + MakeVector3(0.f, 6.f, 0.f));
	const auto save = [&](const char *name) {
		gfx.Clear();
		a.game->Render(gfx);
		gfx.Save(out + "/" + name + ".ppm");
	};
	wait(5.f, [&] { return a.P().GetFront().y > 0.99f; });
	Check((a.P().GetFront() - MakeVector3(0.f, 1.f, 0.f)).GetLength() < 0.01f,
	      "the server turns the player, but not to nowhere");
	wait(0.3f, [] { return false; });
	save("online_numbers");
	{
		using spades::client::Teamplay;
		const Teamplay &team = static_cast<OnlineGame &>(*a.game).GetTeamplay();
		const int self = a.P().GetId(), other = b.P().GetId();
		const auto &pings = team.GetPings();
		const Teamplay::Mark *const leader = team.FindMark(other);
		Check(team.CanShowTeam() && team.CanSendPing() && team.CanShowCompass() && pings.size() == 2 &&
		        pings[0].playerId == other && pings[0].reason == "Here" && pings[0].surfaces == 3 &&
		        pings[1].playerId == 255 && pings[1].reason == "Gr\u00fc\u00dfe" && pings[1].left.endless &&
		        team.GetMarks().size() == 2 && team.FindMark(self) && leader &&
		        leader->reason == "The leader" && leader->color.x == 255,
		      "pings and marks arrive, but not the wrong ones");
	}
	// exttest.py writes down what arrives
	a.pad.buttons = ButtonR3;
	wait(0.2f, [] { return false; });
	a.pad.ry = -1.f;
	wait(0.2f, [] { return false; });
	save("online_server_pie");
	a.pad = PadState();
	Check(count(a) == 1 &&
	        a.game->GetFlashlights().GetBeam(b.P().GetId()).color[0] == 80 &&
	        a.game->GetFlashlights().GetBeam(a.P().GetId()).color[2] == 255,
	      "the server says which colours they have");
	Check(a.IsIn() && a.P().IsAlive(), "nothing that a careless server sends ends the game");
	wait(1.f, [] { return false; });
	Check(!a.game->IsNight(), "and that it is day again");
	save("online_warning");
	a.pad.buttons = ButtonR3;
	wait(0.2f, [] { return false; });
	a.pad = PadState();
	save("online_no_pie");
	wait(0.6f, [] { return false; });
	save("online_error");
	wait(5.f, [&] { return !a.game->HasWorld(); });
	std::printf("     %s\n", a.game->GetEndReason().c_str());
	Check(a.game->GetEndReason().find("Too many kittens") != std::string::npos,
	      "the server can say why it throws somebody out");
	// the menu that is there without one from the server: up is a mark on what one looks at
	const Vector3 ground = b.P().GetPosition() + b.P().GetFront2D() * 4.f + MakeVector3(0.f, 0.f, 3.f);
	wait(1.f, [&] {
		b.Face(ground);
		return false;
	});
	b.pad = PadState();
	b.game->Render(gfx); // it goes by what is on the screen
	b.pad.buttons = ButtonR3;
	wait(0.2f, [] { return false; });
	b.pad.ry = -1.f;
	wait(0.2f, [] { return false; });
	gfx.Clear();
	b.game->Render(gfx);
	gfx.Save(out + "/online_own_pie.ppm");
	b.pad.ry = 0.f;
	wait(0.02f, [] { return false; });
	b.pad = PadState();
	const int own = b.P().GetId();
	const auto &marked = static_cast<OnlineGame &>(*b.game).GetTeamplay().GetPings();
	Check(wait(1.f, [&] { return !marked.empty() && marked.back().reason == "Enemy Here!"; }) &&
	        marked.back().playerId == own &&
	        (marked.back().position - b.P().GetEye()).GetLength() < 30.f,
	      "the quick menu puts a mark on a place, which everybody sees");
	b.game.reset();
	return failures;
}

/** For a server with piqueserver's markers.py: V twice marks the place that one looks at. */
int CheckMarkers(const char *address, const Assets &assets, HostGfx &gfx, const std::string &out) {
	Person a, b;
	const auto wait = [&](float seconds, const std::function<bool()> &done) {
		for (int i = 0; i < static_cast<int>(seconds * 60.f) && !done(); i++) {
			for (Person *p : {&a, &b})
				if (p->game)
					p->game->Update(1.f / 60.f, p->pad);
			usleep(1000000 / 60);
		}
		return done();
	};
	const auto idle = [&](int frames) { wait((frames + .5f) / 60.f, [] { return false; }); };
	const auto join = [&](Person &p, const char *name, bool secondTeam) {
		p.settings.name = name;
		p.game.reset(new OnlineGame(
		  spades::ServerAddress(address, spades::ProtocolVersion::v075), "Test server", p.settings,
		  assets, p.audio, [] {}));
		wait(15.f, [&] { return p.game->HasWorld(); });
		idle(20);
		for (uint32_t button : {secondTeam ? +ButtonDown : 0, +ButtonCross}) {
			p.pad.buttons = button;
			idle(3);
			p.pad.buttons = 0;
			idle(3);
		}
		return wait(5.f, [&] { return p.IsIn() && p.P().IsAlive(); });
	};
	Check(join(a, "Spotter", false) && join(b, "Enemy", true), "one player of each team joins");
	if (!a.IsIn() || !b.IsIn())
		return failures;
	// a marker is made of blocks at the very top
	const auto count = [](Person &p) {
		const auto &map = p.game->GetWorld().GetMap();
		int n = 0;
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++)
				n += map->IsSolid(x, y, 0);
		return n;
	};
	const auto save = [&](const char *name) {
		// the small map needs some pictures until it knows of new blocks
		for (int i = 0; i < 40; i++) {
			gfx.Clear();
			a.game->Render(gfx);
		}
		gfx.Save(out + "/" + name + ".ppm");
	};
	const auto press = [&](int down, int up) {
		a.pad.buttons = ButtonSelect;
		idle(5);
		for (int i = 0; i < 2; i++) {
			a.pad.buttons = ButtonSelect | ButtonR1;
			idle(down);
			a.pad.buttons = ButtonSelect;
			idle(up);
		}
		a.pad.buttons = 0;
		idle(3);
	};
	// at the ground
	wait(3.f, [&] {
		a.Face(a.P().GetEye() + MakeVector3(10.f, 0.f, 4.f));
		return a.pad.rx == 0.f && a.pad.ry == 0.f;
	});
	a.pad.rx = a.pad.ry = 0.f;
	idle(30);
	const int before = count(a);
	save("markers_before");
	// nothing that the left stick does makes one
	for (int i = 0; i < 8; i++) {
		a.pad.ly = i % 4 < 2 ? 1.f : -.45f;
		a.pad.buttons = i & 1 ? ButtonL3 : 0;
		idle(4);
		a.pad = PadState();
		idle(4);
	}
	idle(60);
	Check(count(a) == before, "L3 and the left stick make no marker");
	press(5, 4);
	Check(wait(1.f, [&] { return count(a) > before + 30; }), "Select + R1 twice makes one");
	idle(60);
	int red = 0;
	for (int x = 0; x < 512; x++)
		for (int y = 0; y < 512; y++)
			red += a.game->GetWorld().GetMap()->IsSolid(x, y, 0) &&
			       (a.game->GetWorld().GetMap()->GetColor(x, y, 0) & 0xffffff) == 0x0000ff;
	std::printf("     %d blocks, %d of them red, and %d for the other team\n", count(a) - before, red,
	            count(b) - before);
	Check(red > 20 && red < count(a) - before, "a red one with a black edge");
	Check(count(b) == before, "which the other team does not get");
	save("markers_small");
	a.pad.buttons = ButtonUp;
	idle(3);
	a.pad.buttons = 0;
	idle(30);
	save("markers_map");
	a.pad.buttons = ButtonUp;
	idle(3);
	a.pad.buttons = 0;

	// the server wants 10 seconds between two of them
	const auto walk = [&] {
		idle(60 * 10);
		a.pad.ry = 0.f;
		// to another place each time, because the new one does not show on an old one
		a.pad.rx = 1.f;
		idle(24);
		a.pad.rx = 0.f;
		idle(10);
	};
	walk();
	int now = count(a);
	press(2, 2);
	Check(wait(1.f, [&] { return count(a) != now; }), "also when one is very quick");
	return failures;
}
