// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Runs the same game and renderer on a PC, so they can be checked without a
// console: `make -C ps2 host && ps2/build/host <map.vxl> <assets.bin> <out-dir>`.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <Client/GameMap.h>
#include <Client/Player.h>
#include <Client/Weapon.h>
#include <Core/MemoryStream.h>

#include "../src/key_names.h"
#include "../src/language.h"
#include "../src/offline_game.h"
#include "check.h"
#include "gfx_host.h"

using namespace ps2;
using spades::client::GameMap;
using spades::client::Player;

int failures = 0;

void Check(bool ok, const char *what) {
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	std::fflush(stdout);
	if (!ok)
		failures++;
}

/** Everything that was shown until now has to be in translations.txt. */
static void CheckTexts() {
	const std::string missing = GetUntranslated();
	std::printf("%s", missing.c_str());
	Check(missing.empty(), "every text is translated");
}

/** Servers name the keys of a PC; most of these are from scripts that servers use. */
static void CheckKeyNames() {
	static const char *const lines[][2] = {
	  {"Press [E] to open", "Press [D-pad down] to open"},
	  {"[e] open  [V] lock", "[D-pad down] open  [Select + R1] lock"},
	  {"Press E to open, or press 'v'", "Press D-pad down to open, or press 'Select + R1'"},
	  {"Use the E key", "Use the D-pad down key"},
	  {"SCOPE and HOLD <V> (sneak) to launch", "SCOPE and HOLD <Select + R1> (sneak) to launch"},
	  {"* Press V twice to SPOT an enemy", "* Press Select + R1 twice to SPOT an enemy"},
	  {"Press V(sneak) to move up", "Press Select + R1(sneak) to move up"},
	  {"Press the SNEAK key (V)", "Press the SNEAK key (Select + R1)"},
	  {"Hold CTRL, press R, M and [SPACE]", "Hold Circle, press Square, M and [SPACE]"},
	  // these are not about keys
	  {"Sector E3 is claimed (E)", "Sector E3 is claimed (E)"},
	  {"[F] Eve pressed on, vs. R", "[F] Eve pressed on, vs. R"},
	  {"Press Enter", "Press Enter"},
	  {"Press \u00c9 or E\u00c9", "Press \u00c9 or E\u00c9"},
	  {"press ", "press "},
	  {"E", "E"},
	  {"[E", "[E"},
	  {"", ""},
	};
	bool right = true;
	for (const auto &line : lines) {
		const std::string shown = WithButtons(line[0], false);
		if (shown != line[1])
			std::printf("     \"%s\" became \"%s\"\n", line[0], shown.c_str());
		right = right && shown == line[1];
	}
	Check(right, "servers' texts name the buttons instead of a PC's keys");
	Check(WithButtons("Press [E] to open", true) == "Press [Square] to open",
	      "with a block in one's hands, too");
}

namespace {
	std::vector<unsigned char> ReadFile(const char *path) {
		std::vector<unsigned char> data;
		if (FILE *f = std::fopen(path, "rb")) {
			for (int c; (c = std::fgetc(f)) != EOF;)
				data.push_back(static_cast<unsigned char>(c));
			std::fclose(f);
		}
		return data;
	}

	struct Session {
		LogAudio audio;
		HostGfx gfx;
		std::string out;
		Settings settings;
		std::unique_ptr<Game> game;

		Player &P() { return game->GetPlayer(); }

		void Run(const PadState &pad, float seconds) {
			for (int i = 0; i < static_cast<int>(seconds * 60.f + 0.5f); i++)
				game->Update(1.f / 60.f, pad);
		}
		void Idle(float seconds) { Run(PadState(), seconds); }
		void Hold(uint32_t buttons, float seconds) {
			PadState pad;
			pad.buttons = buttons;
			Run(pad, seconds);
		}
		void Tap(uint32_t button) {
			Hold(button, 0.05f);
			Idle(0.05f);
		}
		/** The third item of the menu. */
		void Respawn() {
			Tap(ButtonStart);
			Tap(ButtonDown);
			Tap(ButtonDown);
			Tap(ButtonCross);
		}
		void Stick(float rx, float ry, float seconds) {
			PadState pad;
			pad.rx = rx;
			pad.ry = ry;
			Run(pad, seconds);
		}
		void Save(const char *name) {
			gfx.Clear();
			game->Render(gfx);
			gfx.Save(out + "/" + name + ".ppm");
		}
		int CountSolid() {
			const auto p = P().GetPosition();
			int n = 0;
			for (int x = (int)p.x - 8; x <= (int)p.x + 8; x++)
				for (int y = (int)p.y - 8; y <= (int)p.y + 8; y++)
					for (int z = 0; z < 64; z++)
						n += game->GetWorld().GetMap()->IsSolid(x, y, z);
			return n;
		}
		bool WaitForTool(Player::ToolType tool) {
			for (int i = 0; i < 4 && P().GetTool() != tool; i++)
				Tap(ButtonR1);
			Idle(0.6f);
			return P().GetTool() == tool;
		}
	};
} // namespace

int main(int argc, char **argv) {
	if (argc < 4 || argc > 6) {
		std::fprintf(stderr, "usage: host <map.vxl> <assets.bin> <out-dir> [night, or the address of a "
		                     "private test server, or room and \"<code> <password>\"]\n");
		return 2;
	}
	const std::vector<unsigned char> vxl = ReadFile(argv[1]), pack = ReadFile(argv[2]);
	const Assets assets(pack.data(), pack.size());

	Session s;
	s.out = argv[3];
	{
		const Assets::Blob sheet = assets.GetSheet();
		const uint32_t *palette =
		  reinterpret_cast<const uint32_t *>(sheet.data + SheetSize * SheetSize);
		std::vector<uint32_t> pixels(SheetSize * SheetSize);
		for (std::size_t i = 0; i < pixels.size(); i++)
			pixels[i] = palette[sheet.data[i]];
		s.gfx.SetSheet(pixels, SheetSize, SheetSize);
	}
#ifdef OPENSPADES_WEBRTC
	if (argc == 6 && !std::strcmp(argv[4], "room")) {
		CheckRoom(vxl, assets, s.gfx, s.out, argv[5]);
		CheckTexts();
		std::printf("%d failure(s)\n", failures);
		return failures ? 1 : 0;
	}
#endif
	if (argc == 6)
		return (std::strcmp(argv[5], "markers") ? CheckExtensions : CheckMarkers)(argv[4], assets,
		                                                                          s.gfx, s.out)
		         ? 1
		         : 0;
	if (argc == 5 && !std::strcmp(argv[4], "night")) {
		CheckNight(vxl, s.gfx, assets, s.out);
		return failures ? 1 : 0;
	}
	if (argc == 5) {
		CheckAppOnline(vxl, assets, s.gfx, s.out);
		CheckOnline(argv[4], assets, s.gfx, s.out);
		CheckTexts();
		std::printf("%d failure(s)\n", failures);
		return failures ? 1 : 0;
	}
	CheckNetwork();
#ifdef OPENSPADES_WEBRTC
	CheckWebRtc();
#endif
	CheckKeyNames();
	CheckPieMenu();
	CheckServerParts(s.gfx, assets, s.out);
	CheckNight(vxl, s.gfx, assets, s.out);
	CheckWorld(vxl, s.gfx, s.out);
	CheckApp(vxl, assets, s.gfx, s.out);

	s.game.reset(new OfflineGame(vxl.data(), vxl.size(), s.settings, assets, s.audio));

	// --- moving -----------------------------------------------------------------
	s.Idle(2.f);
	s.Save("spawn");
	// grass comes a little later than the ground
	for (int i = 0; i < 16; i++) {
		s.gfx.Clear();
		s.game->Render(s.gfx);
	}
	s.gfx.samples = 4;
	s.Save("grass");
	std::printf("     %d blades of grass\n", s.gfx.blades);
	s.Stick(0.f, .5f, .4f);
	s.Save("grass_down");
	s.Stick(0.f, -.5f, .4f);
	s.Hold(ButtonCircle, .5f);
	s.Save("grass_crouched");
	s.Tap(ButtonCircle);
	s.gfx.samples = 1;
	Check(s.P().IsOnGroundOrWade(), "player settles on the ground");
	Check(s.P().GetTool() == Player::ToolWeapon, "player starts with the rifle in hand");

	float z = s.P().GetPosition().z;
	s.Hold(ButtonCross, 0.2f);
	Check(s.P().GetPosition().z < z - 0.5f, "cross jumps");
	Check(s.audio.Has(SoundId::Jump), "jumping makes a sound");
	s.Idle(1.5f);
	Check(s.audio.Has(SoundId::Land), "landing makes a sound");

	PadState walk;
	walk.ly = -1.f;
	auto start = s.P().GetPosition();
	s.Run(walk, 1.5f);
	auto moved = s.P().GetPosition();
	Check(std::hypot(moved.x - start.x, moved.y - start.y) > 1.f, "left stick walks");
	Check(s.audio.Has(SoundId::Footstep1, SoundId::Footstep8), "footsteps make sounds");
	{
		PadState light;
		light.ly = -0.5f;
		auto speed = [&] {
			const spades::Vector3 v = s.P().GetVelocity();
			return std::hypot(v.x, v.y);
		};
		s.Run(walk, 0.5f);
		const float normal = speed();
		s.Idle(0.5f);
		s.audio.log.clear();
		s.Run(light, 1.f);
		std::printf("     speed: walking %.3f, light push %.3f\n", normal, speed());
		Check(speed() > 0.05f && speed() < normal * 0.7f &&
		        !s.audio.Has(SoundId::Footstep1, SoundId::Footstep8),
		      "a light push walks slowly and quietly");
		s.Tap(ButtonCircle);
		s.Idle(0.3f);
		Check(s.P().GetInput().crouch, "circle crouches");
		s.Tap(ButtonCircle);
		s.Idle(0.3f);
		Check(!s.P().GetInput().crouch, "circle again stands up");
	}
	{
		const auto tool = s.P().GetTool();
		s.Hold(ButtonSelect, 0.1f);
		s.Hold(ButtonSelect | ButtonR1, 0.1f);
		Check(s.P().GetInput().sneak && s.P().GetTool() == tool,
		      "Select + R1 is the key for walking quietly, and changes no tool");
		s.Hold(ButtonSelect, 0.1f);
		Check(!s.P().GetInput().sneak, "until one lets go of R1");
		s.Idle(0.1f);
		s.Save("after_key");
	}
	walk.buttons = ButtonL3;
	s.Run(walk, 0.1f);
	walk.buttons = 0;
	s.Run(walk, 0.7f);
	Check(s.P().GetInput().sprint, "one press of L3 keeps sprinting");
	Check(s.audio.Has(SoundId::Run1, SoundId::Run12), "sprinting has its own footsteps");
	s.Save("sprint");
	s.audio.log.clear();
	walk.buttons = ButtonR2;
	s.Run(walk, 0.1f);
	Check(!s.audio.Has(SoundId::RifleFire), "no shooting while sprinting");
	s.Run(walk, 0.6f);
	Check(!s.P().GetInput().sprint && s.audio.Has(SoundId::RifleFire),
	      "R2 ends the sprint and then shoots");
	s.Respawn();
	s.Idle(1.5f);
	{
		walk.buttons = 0;
		s.Tap(ButtonL3);
		bool sprints = false;
		for (int i = 0; i < 60; i++) {
			s.Run(walk, 1.f / 60.f);
			sprints = sprints || s.P().GetInput().sprint;
		}
		Check(sprints, "L3 just before walking sprints, too");
		// Whatever the left stick does, it must not look like pressing V twice within half a
		// second, which marks a place on some servers.
		PadState stick;
		bool before = true;
		float age = 0.f, least = 100.f;
		int presses = 0;
		for (int i = 0, left = 0; i < 60 * 120; i++) {
			if (left-- <= 0) {
				left = rand() % 25;
				stick.ly = (rand() % 5 - 2) * .5f * (rand() % 2 ? .9f : 1.f);
				stick.buttons = rand() % 2 ? ButtonL3 : 0;
			}
			s.Run(stick, 1.f / 60.f);
			const bool now = s.P().GetInput().sneak;
			age += 1.f / 60.f;
			if (now && !before) {
				least = std::min(least, presses++ ? age : least);
				age = 0.f;
			}
			before = now;
		}
		std::printf("     walks quietly %d times, at least %.2f s apart\n", presses, least);
		Check(presses > 20 && least > .6f, "the left stick never presses that key twice");
		s.Respawn();
		s.Idle(1.5f);
	}

	// --- guns -------------------------------------------------------------------
	s.audio.log.clear();
	int ammo = s.P().GetWeapon().GetAmmo();
	float pitchBefore = s.P().GetFront().z;
	s.Hold(ButtonR2, 0.05f);
	s.Save("rifle_fire");
	s.Idle(0.6f);
	Check(s.P().GetWeapon().GetAmmo() == ammo - 1, "R1 fires one shot");
	Check(s.audio.Has(SoundId::RifleFire) && s.audio.Has(SoundId::RifleRaise) == false,
	      "the rifle is heard");
	Check(s.audio.Has(SoundId::ImpactBlock), "the bullet is heard hitting a block");
	Check(s.P().GetFront().z < pitchBefore - 0.001f, "recoil moves the view up");
	int stock = s.P().GetWeapon().GetStock();
	s.Tap(ButtonSquare);
	s.Idle(1.f);
	s.Save("rifle_reload");
	s.Idle(2.f);
	Check(s.P().GetWeapon().GetAmmo() == ammo && s.P().GetWeapon().GetStock() == stock - 1 &&
	        !s.P().IsAwaitingReloadCompletion(),
	      "square reloads the rifle");
	s.Hold(ButtonL2, 0.6f);
	s.gfx.samples = HostGfx::MaxSamples;
	s.Save("rifle_aim");
	s.gfx.samples = 1;
	Check(s.game->IsZoomed(), "a view through the sights is one");

	const spades::Vector3 place = s.P().GetPosition();
	s.settings.ChooseGun(1);
	s.Idle(0.1f);
	Check(s.P().GetWeaponType() == RIFLE_WEAPON, "the gun stays the same in this life");
	s.Respawn();
	s.Idle(1.2f);
	Check(s.P().GetWeaponType() == SMG_WEAPON, "the next life has the chosen gun");
	s.Save("smg");
	ammo = s.P().GetWeapon().GetAmmo();
	s.Hold(ButtonR2, 0.5f);
	Check(s.P().GetWeapon().GetAmmo() <= ammo - 4, "the SMG fires automatically");
	s.Hold(ButtonL2, 0.6f);
	s.Save("smg_aim");
	s.settings.ChooseGun(1);
	s.Respawn();
	s.Idle(1.2f);
	Check(s.P().GetWeaponType() == SHOTGUN_WEAPON, "and the one after that");
	s.Save("shotgun");
	ammo = s.P().GetWeapon().GetAmmo();
	for (int i = 0; i < 3; i++) {
		s.Hold(ButtonR2, 0.05f);
		s.Idle(1.1f);
	}
	Check(s.P().GetWeapon().GetAmmo() == ammo - 3, "the shotgun fires three shells");
	s.Tap(ButtonSquare);
	s.Idle(0.1f);
	s.Save("shotgun_shell");
	s.Idle(3.4f);
	Check(s.P().GetWeapon().GetAmmo() == ammo && !s.P().IsAwaitingReloadCompletion(),
	      "the shotgun reloads shell by shell");
	s.Hold(ButtonL2, 0.6f);
	s.Save("shotgun_aim");
	s.settings.ChooseGun(1);
	s.Respawn();
	// leave the ground at the start as it is
	s.P().SetPosition(place);
	s.Idle(1.2f);

	// --- spade ------------------------------------------------------------------
	s.audio.log.clear();
	Check(s.WaitForTool(Player::ToolSpade), "R1 reaches the spade");
	Check(s.audio.Has(SoundId::SpadeRaise), "taking out the spade is heard");
	s.Stick(0.f, 1.f, 0.6f);
	s.Save("spade");
	int before = s.CountSolid();
	s.Hold(ButtonR2, 0.3f);
	s.Save("spade_hit");
	s.Hold(ButtonR2, 0.9f);
	s.Idle(0.05f);
	s.Save("spade_fragments");
	{
		s.P().SetHeldBlockColor(spades::IntVector3::Make(1, 2, 3));
		s.Tap(ButtonDown);
		const auto seen =
		  s.game->GetWorld().WeaponRayCast(s.P().GetEye(), s.P().GetFront(), s.P().GetId());
		const uint32_t c = s.game->GetWorld().GetMap()->GetColorWrapped(
		  seen.blockPos.x, seen.blockPos.y, seen.blockPos.z);
		const spades::IntVector3 color = s.P().GetBlockColor();
		Check(seen.hit && s.P().GetTool() == Player::ToolSpade &&
		        color == spades::IntVector3::Make(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff),
		      "down copies a colour with the spade, too");
	}
	int after = s.CountSolid();
	std::printf("     solid blocks nearby: %d -> %d\n", before, after);
	Check(after < before, "R2 with the spade removes blocks");
	Check(s.audio.Has(SoundId::SpadeHitBlock) && s.audio.Has(SoundId::BlockDestroy),
	      "digging is heard");
	s.Stick(1.f, 0.f, 0.5f);
	before = s.CountSolid();
	s.Hold(ButtonL2, 0.7f);
	s.Save("spade_dig");
	s.Hold(ButtonL2, 0.9f);
	s.Idle(0.3f);
	after = s.CountSolid();
	Check(after < before, "L2 with the spade digs a column");

	// --- blocks -----------------------------------------------------------------
	s.Stick(1.f, 0.f, 0.5f); // to untouched ground a couple of blocks ahead
	while (s.P().GetFront().z < 0.7f)
		s.Stick(0.f, 0.5f, 1.f / 60.f);
	while (s.P().GetFront().z > 0.75f)
		s.Stick(0.f, -0.5f, 1.f / 60.f);
	s.audio.log.clear();
	s.Tap(ButtonTriangle);
	s.Tap(ButtonDown);
	s.Tap(ButtonDown);
	Check(s.P().GetTool() == Player::ToolBlock, "triangle selects the block tool");
	s.Idle(0.8f);
	s.Save("block");
	before = s.CountSolid();
	int blocks = s.P().GetNumBlocks();
	s.Hold(ButtonL2, 0.1f);
	s.Idle(0.6f);
	after = s.CountSolid();
	Check(after == before + 1 && s.P().GetNumBlocks() == blocks - 1, "L2 places one block");
	Check(s.audio.Has(SoundId::Build), "building is heard");
	s.Save("built");
	s.Tap(ButtonSquare);

	while (!s.P().IsBlockCursorActive())
		s.Stick(0.5f, 0.f, 1.f / 60.f);
	before = s.CountSolid();
	blocks = s.P().GetNumBlocks();
	{
		PadState pad;
		pad.buttons = ButtonR2;
		s.Run(pad, 0.1f);
		const spades::IntVector3 start = s.P().GetBlockCursorPos();
		pad.rx = 0.5f;
		for (int i = 0; i < 120; i++) {
			const spades::IntVector3 now = s.P().GetBlockCursorPos();
			if (s.P().IsBlockCursorActive() &&
			    std::abs(now.x - start.x) + std::abs(now.y - start.y) >= 2)
				break;
			s.Run(pad, 1.f / 60.f);
		}
		s.Save("line");
	}
	s.Idle(0.6f);
	after = s.CountSolid();
	std::printf("     blocks in the line: %d\n", after - before);
	// as online, cells of the line that were solid already are paid for too
	Check(after >= before + 2 && s.P().GetNumBlocks() <= blocks - (after - before),
	      "holding R2 builds a line");
	s.Save("line_built");

	// --- grenades ---------------------------------------------------------------
	s.audio.log.clear();
	Check(s.WaitForTool(Player::ToolGrenade), "R1 reaches the grenade");
	s.Respawn();
	s.WaitForTool(Player::ToolGrenade);
	s.Save("grenade");
	int grenades = s.P().GetNumGrenades();
	s.Hold(ButtonR2, 0.3f);
	s.Idle(0.25f);
	s.Save("grenade_thrown");
	Check(s.P().GetNumGrenades() == grenades - 1, "R2 throws a grenade");
	before = s.CountSolid();
	for (int i = 0; i < 300 && !s.audio.Has(SoundId::GrenadeExplode1, SoundId::GrenadeExplodeFar);
	     i++)
		s.game->Update(1.f / 60.f, PadState());
	Check(s.audio.Has(SoundId::GrenadeThrow) &&
	        s.audio.Has(SoundId::GrenadeExplode1, SoundId::GrenadeExplode2),
	      "the grenade is heard");
	s.Idle(0.05f);
	s.Save("explosion");
	Check(s.CountSolid() <= before, "the explosion leaves a hole");
	s.Idle(1.f);

	// --- a tower that loses its foot falls ----------------------------------------
	s.Respawn();
	s.Idle(1.2f);
	{
		auto &world = s.game->GetWorld();
		const auto p = s.P().GetPosition();
		const int x = (int)p.x + 3, y = (int)p.y + 9;
		int ground = 0;
		while (!world.GetMap()->IsSolid(x, y, ground))
			ground++;
		for (int h = 1; h <= 9; h++)
			world.CreateBlock(spades::IntVector3::Make(x + (h > 6 ? h - 7 : 0), y, ground - h),
			                  spades::IntVector3::Make(255, 120 + h * 10, 0));
		s.Idle(0.1f);
		s.audio.log.clear();
		std::vector<spades::IntVector3> foot = {spades::IntVector3::Make(x, y, ground - 1)};
		world.DestroyBlock(foot);
		s.Idle(0.5f);
		s.Save("falling");
		Check(s.audio.Has(SoundId::BlockFall), "loose blocks fall with a sound");
		Check(!world.GetMap()->IsSolid(x, y, ground - 5), "the tower is gone from the map");
		s.Idle(0.6f);
		s.Save("fallen");
	}

	// --- damage -------------------------------------------------------------------
	s.audio.log.clear();
	s.P().SetPosition(s.P().GetPosition() - spades::MakeVector3(0, 0, 14));
	float fallTime = 0.f;
	while (s.P().GetHealth() == 100 && fallTime < 4.f) {
		s.Idle(1.f / 60.f);
		fallTime += 1.f / 60.f;
	}
	std::printf("     health after the fall: %d\n", s.P().GetHealth());
	Check(s.P().GetHealth() < 100 && s.audio.Has(SoundId::FleshLocal1, SoundId::FleshLocal4),
	      "a long fall hurts");
	s.Idle(0.05f);
	s.Save("hurt");
	s.WaitForTool(Player::ToolGrenade);
	s.Stick(0.f, 1.f, 1.2f);
	s.Hold(ButtonR2, 1.5f);
	s.Idle(2.f);
	Check(!s.P().IsAlive(), "standing on a grenade kills");
	s.Tap(ButtonLeft);
	s.Save("dead");
	s.Idle(6.f);
	Check(s.P().IsAlive() && s.P().GetHealth() == 100, "the player comes back");
	Check(s.P().GetWeaponType() == SHOTGUN_WEAPON, "with the gun chosen in the meantime");
	s.settings.nextGun = 0;
	s.Respawn();
	s.Idle(1.f);

	// --- looking around -----------------------------------------------------------------
	s.Respawn();
	s.Idle(1.f);
	{
		auto turned = [&](float rx, float ry, uint32_t buttons, float seconds) {
			const spades::Vector3 before = s.P().GetFront();
			PadState pad;
			pad.rx = rx;
			pad.ry = ry;
			pad.buttons = buttons;
			s.Run(pad, seconds);
			const spades::Vector3 after = s.P().GetFront();
			return std::acos(std::min(1.f, spades::Vector3::Dot(before, after))) * 57.3f;
		};
		Check(turned(0.15f, -0.1f, 0, 0.5f) < 0.01f, "a stick that rests off centre does nothing");
		const float slow = turned(0.5f, 0.f, 0, 0.2f), fast = turned(1.f, 0.f, 0, 0.2f);
		std::printf("     degrees in 0.2 s: half %.1f, full %.1f\n", slow, fast);
		Check(slow > 1.f && slow < fast * 0.4f, "a light push looks around slowly");
		s.Hold(ButtonL2, 0.6f);
		const float aimed = turned(1.f, 0.f, ButtonL2, 0.2f);
		std::printf("     aiming, full %.1f\n", aimed);
		Check(aimed < fast * 0.6f, "aiming turns more slowly");

		// an enemy right there, who does not fall down
		s.Respawn();
		s.Idle(1.f);
		s.game->Render(s.gfx); // how thick the fog is
		const spades::Vector3 there = s.P().GetEye() + s.P().GetFront() * 2.f;
		auto withEnemy = [&](float rx, int frames) {
			const spades::Vector3 before = s.P().GetFront();
			PadState pad;
			pad.rx = rx;
			for (int i = 0; i < frames; i++) {
				s.game->GetWorld().GetPlayer(1)->SetPosition(there);
				s.game->Update(1.f / 60.f, pad);
			}
			return std::acos(std::min(1.f, spades::Vector3::Dot(before, s.P().GetFront()))) * 57.3f;
		};
		spades::client::World &world = s.game->GetWorld();
		world.SetPlayer(1, std::unique_ptr<Player>(new Player(
		                     world, 1, RIFLE_WEAPON, 1, there, spades::IntVector3(0, 200, 0))));
		const float still = withEnemy(0.f, 30);
		const float helped = withEnemy(0.6f, 6);
		withEnemy(-0.6f, 6);
		s.settings.assist = 0;
		const float alone = withEnemy(0.6f, 6);
		s.settings.assist = 2;
		world.SetPlayer(1, nullptr);
		std::printf("     on an enemy: %.2f degrees, without help %.2f\n", helped, alone);
		Check(still < 0.01f, "an enemy does not pull the view");
		Check(helped > alone * 0.3f && helped < alone * 0.5f, "but slows the stick down");
		s.Idle(0.6f);

		// the same at every frame rate
		float distance[3], height[3];
		for (int i = 0; i < 3; i++) {
			const float dt = i == 0 ? 1.f / 60.f : i == 1 ? 1.f / 47.f : 1.f / 31.f;
			s.Respawn();
			// away from the holes that the checks before this one left
			spades::Vector3 at = s.P().GetPosition() + spades::MakeVector3(12.f, 12.f, 0.f);
			at.z = 0.f;
			while (!s.game->GetWorld().GetMap()->IsSolid((int)at.x, (int)at.y, (int)at.z))
				at.z += 1.f;
			at.z -= 2.4f;
			s.P().SetPosition(at);
			s.Idle(1.f);
			const spades::Vector3 from = s.P().GetPosition();
			PadState pad;
			pad.lx = 1.f;
			for (float t = 0.f; t < 1.f; t += dt)
				s.game->Update(dt, pad);
			const spades::Vector3 to = s.P().GetPosition();
			distance[i] = std::hypot(to.x - from.x, to.y - from.y);
			s.Idle(1.f);
			pad = PadState();
			pad.buttons = ButtonCross;
			const float ground = s.P().GetEye().z;
			height[i] = 0.f;
			for (float t = 0.f; t < 1.f; t += dt) {
				s.game->Update(dt, pad);
				pad.buttons = 0;
				height[i] = std::max(height[i], ground - s.P().GetEye().z);
			}
		}
		std::printf("     60, 47 and 31 FPS: walked %.2f %.2f %.2f, jumped %.2f %.2f %.2f\n",
		            distance[0], distance[1], distance[2], height[0], height[1], height[2]);
		Check(std::fabs(distance[1] / distance[0] - 1.f) < 0.05f &&
		        std::fabs(distance[2] / distance[0] - 1.f) < 0.1f &&
		        std::fabs(height[1] / height[0] - 1.f) < 0.05f &&
		        std::fabs(height[2] / height[0] - 1.f) < 0.1f,
		      "walking and jumping do not depend on the frame rate");
	}

	// --- menu and map -------------------------------------------------------------------
	{
		Settings &settings = s.settings;
		s.audio.log.clear();
		s.Tap(ButtonStart);
		s.Save("menu");
		s.Tap(ButtonR1);
		s.Hold(ButtonR2, 0.3f);
		Check(!s.audio.Has(SoundId::RifleFire), "no shooting while the menu is open");
		auto select = [&](int steps) {
			for (int i = 0; i < steps; i++)
				s.Tap(ButtonDown);
		};
		s.Tap(ButtonRight);
		s.Tap(ButtonRight);
		Check(settings.lookSpeed == 7, "the menu changes the look speed");
		s.Tap(ButtonLeft);
		s.Tap(ButtonLeft);
		s.Tap(ButtonR1);
		s.Tap(ButtonRight);
		Check(settings.video == Settings::Video::Progressive720, "the menu changes the video mode");
		s.Save("menu_confirm");
		s.Idle(12.5f);
		Check(settings.video == Settings::Video::Progressive480, "the old video mode comes back");
		s.Tap(ButtonRight);
		s.Tap(ButtonCross);
		s.Idle(12.5f);
		Check(settings.video == Settings::Video::Progressive720, "cross keeps the video mode");
		s.Save("menu_wide");
		select(6);
		for (bool Settings::*effect : {&Settings::sunlight, &Settings::naturalFog, &Settings::waves,
		                               &Settings::grass, &Settings::clouds, &Settings::glow, &Settings::lensFlare}) {
			s.Tap(ButtonRight);
			Check(!(settings.*effect), "the menu switches an effect off");
			select(1);
		}
		s.Tap(ButtonRight);
		Check(settings.motionBlur, "the menu switches motion blur on");
		s.Save("menu_simple");
		settings.sunlight = settings.naturalFog = settings.waves = settings.grass = settings.clouds =
		  settings.glow = settings.lensFlare = true;
		settings.motionBlur = false;
		s.Tap(ButtonCircle);
		s.Save("wide");
		s.Tap(ButtonUp);
		s.Save("map_wide");
		s.Tap(ButtonUp);
		settings.video = Settings::Video::Progressive480;
		for (int i = 0; i < Settings::NumDistances; i++) {
			settings.offlineDistance = i;
			settings.field = std::min(i * 2, Settings::NumFields - 1);
			static const char *const Names[] = {"short_low", "medium", "far_high", "further", "furthest"};
			s.Idle(2.f);
			s.Save(Names[i]);
			std::printf("     %d blocks: %d faces\n", Settings::Distances[i], s.gfx.faces);
		}
		settings = Settings();

		s.Tap(ButtonUp);
		s.Save("map");
		s.Tap(ButtonRight);
		Check(settings.smallMap == Settings::SmallMap::Far, "the map screen changes the small map");
		s.Tap(ButtonUp);
		s.Idle(0.6f);
		s.Save("small_map_far");
		s.Tap(ButtonLeft);
		Check(settings.smallMap == Settings::SmallMap::Off, "d-pad left changes the small map too");
		s.Hold(ButtonLeft, 0.05f);
		Check(settings.smallMap == Settings::SmallMap::Near, "and goes round");
		s.Save("small_map_comes");
		s.Idle(0.2f);
		s.Save("small_map_near");
		s.Hold(ButtonLeft, 0.05f);
		s.Save("small_map_grows");
		settings.smallMap = Settings::SmallMap::Near;
		s.Idle(0.2f);
		s.audio.log.clear();
		const auto brightness = [&] {
			s.Save("flashlight");
			const uint32_t c = s.gfx.At(280, 250);
			return (c & 255) + ((c >> 8) & 255) + ((c >> 16) & 255);
		};
		const uint32_t before = brightness();
		s.Tap(ButtonRight);
		s.Idle(1.f);
		Check(brightness() > before + 15, "d-pad right lights up the ground");
		Check(s.audio.Has(SoundId::Flashlight), "the flashlight clicks");
		s.Save("flashlight_on");
		s.Tap(ButtonRight);
		Check(brightness() < before + 5, "and goes off again");
		settings = Settings();

		s.Tap(ButtonTriangle);
		if (s.P().GetTool() != Player::ToolBlock)
			s.Tap(ButtonTriangle);
		s.Idle(0.6f);
		const auto color = [&] {
			const auto c = s.P().GetBlockColor();
			return (c.x << 16) | (c.y << 8) | c.z;
		};
		const auto shown = [&](int index) {
			const auto c = Hud::PaletteColor(index);
			return (c.x << 16) | (c.y << 8) | c.z;
		};
		int index = 0;
		while (index < 64 && shown(index) != color())
			index++;
		s.Tap(ButtonDown);
		index = (index + 1) & 63;
		Check(color() == shown(index), "d-pad down takes the next colour");
		const auto front = s.P().GetFront();
		PadState pick;
		pick.buttons = ButtonDown;
		s.Run(pick, 0.1f);
		index = (index + 1) & 63;
		pick.ry = 1.f;
		s.Run(pick, 0.1f);
		s.Save("choose_color");
		index = (index + 8) & 63;
		Check(color() == shown(index), "held down, the right stick chooses one");
		Check(s.P().GetFront().x == front.x && s.P().GetFront().z == front.z,
		      "without looking around");
		s.Idle(0.1f);
	}

	// --- light ----------------------------------------------------------------------
	{
		spades::MemoryStream stream(reinterpret_cast<const char *>(vxl.data()), vxl.size());
		const spades::Handle<GameMap> map{GameMap::Load(&stream), false};
		const auto fogColor = spades::IntVector3::Make(128, 232, 255);
		std::unique_ptr<SurfaceMap> changed(new SurfaceMap(*map, fogColor));
		changed->SetSunlight(true);
		std::srand(2);
		for (int i = 0; i < 4000; i++) {
			// towers, holes and tunnels close to each other, across the edge of the map
			const int x = (std::rand() % 24 - 12) & 511, y = (std::rand() % 24 - 12) & 511;
			const int z = 20 + std::rand() % 43;
			map->Set(x, y, z, std::rand() % 3 == 0, 0x64336699U);
			changed->Update();
		}
		for (int i = 0; i < 1000; i++)
			changed->Update();
		std::unique_ptr<SurfaceMap> fresh(new SurfaceMap(*map, fogColor));
		fresh->SetSunlight(true);
		int different = 0, wrong = 0, shaded = 0;
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++) {
				const uint32_t cell = fresh->At(x, y);
				different += changed->At(x, y) != cell;
				bool sunny = true;
				for (int k = 1; k <= SurfaceMap::Top(cell); k++)
					if (map->IsSolidWrapped(x, y - k, SurfaceMap::Top(cell) - k))
						sunny = false;
				wrong += sunny != !(cell & SurfaceMap::Shaded);
				shaded += !sunny;
			}
		std::printf("     %d columns in the shadow\n", shaded);
		Check(different == 0, "light follows digging and building");
		Check(wrong == 0, "shadows are where something is in the way of the sun");
	}

	// --- the view -------------------------------------------------------------------
	s.Stick(0.f, 1.f, 2.f);
	s.gfx.shadowFaces = 0;
	s.Save("look_down");
	Check(s.gfx.shadowFaces > 0, "one sees one's own shadow");
	s.Stick(0.f, -1.f, 4.f);
	s.Save("look_up");
	s.Respawn();
	s.Idle(1.f);
	s.Tap(ButtonSelect);
	s.Save("help");
	s.Tap(ButtonSelect);
	{
		const int gun = s.WaitForTool(Player::ToolWeapon);
		s.Hold(ButtonR2, 0.1f);
		s.Idle(1.f);
		s.Hold(ButtonSelect, 0.2f);
		s.Hold(ButtonSelect | ButtonSquare, 0.1f);
		s.Hold(ButtonSelect, 0.1f);
		s.Idle(0.1f);
		s.Save("hidden_hint");
		const bool reloading = s.P().GetWeapon().IsReloading();
		s.Idle(3.f);
		s.Save("hidden");
		Check(gun && s.game->IsHudHidden() && !reloading,
		      "SELECT + SQUARE hides the display, and does not reload");
		s.Tap(ButtonStart);
		s.Save("hidden_menu");
		s.Tap(ButtonStart);
		s.Hold(ButtonSelect | ButtonSquare, 0.1f);
		s.Idle(0.1f);
		s.Save("shown_again");
		Check(!s.game->IsHudHidden(), "and shows it again");
	}

	// --- shake everything -------------------------------------------------------------
	std::srand(1);
	PadState pad;
	bool drawn = true;
	for (int i = 0; i < 60 * 60; i++) {
		if (i % 15 == 0) {
			pad.buttons = (std::rand() & 0xffff) & (std::rand() & 0xffff) &
			              ~(uint32_t)(i % 900 ? ButtonStart | ButtonUp : 0);
			pad.lx = (std::rand() % 201 - 100) / 100.f;
			pad.ly = (std::rand() % 201 - 100) / 100.f;
			pad.rx = (std::rand() % 201 - 100) / 100.f;
			pad.ry = (std::rand() % 201 - 100) / 100.f;
		}
		s.game->Update((1 + i % 3) / 90.f, pad);
		if (i % 60 == 0) {
			s.gfx.Clear();
			s.game->Render(s.gfx);
			// The world fills the screen: nothing may stay in the clear colour. The
			// centre column is free of the display's pictures except the sight.
			for (int y = 0; y < HostGfx::Height; y++)
				if (s.gfx.At(HostGfx::Width / 3, y) == 0x80000000U)
					drawn = false;
		}
	}
	Check(drawn, "a minute of random input draws full pictures");
	Check(s.gfx.missingFaces == 0, "no block is left out for being too close");
	Check(s.gfx.wrongPairs == 0 && s.gfx.modelFaces > 0, "DMA gets four faces of a model at a time");
	Check(s.gfx.wrongModels == 0, "VU1 only gets models that the GS can draw as they are");

	// --- a map that leaves hardly any memory -----------------------------------------
	check::freeMemory = 0;
	s.settings = Settings();
	s.game.reset(new OfflineGame(vxl.data(), vxl.size(), s.settings, assets, s.audio));
	s.Idle(1.f);
	pad = PadState();
	pad.ly = -1.f;
	pad.rx = 0.4f;
	bool nearDrawn = true;
	for (int i = 0; i < 6; i++) {
		s.Run(pad, 1.f);
		s.Stick(0.f, -1.f, 1.f);
		s.Save("little_memory_sky");
		const uint32_t sky = s.gfx.At(HostGfx::Width / 3, HostGfx::Height / 2);
		s.Stick(0.f, 1.f, 0.7f);
		s.Save(("little_memory" + std::to_string(i)).c_str());
		for (int y = HostGfx::Height * 3 / 4; y < HostGfx::Height; y++)
			if (s.gfx.At(HostGfx::Width / 3, y) == sky)
				nearDrawn = false;
	}
	Check(nearDrawn, "with little memory, what is close is still drawn");

	CheckCorpses();
	CheckTexts();
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
