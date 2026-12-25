// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Runs the same game and renderer on a PC, so they can be checked without a
// console: `make -C ps2 host && ps2/build/host <map.vxl> <assets.bin> <out-dir>`.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <Client/GameMap.h>
#include <Client/Player.h>
#include <Client/Weapon.h>

#include "../src/game.h"
#include "gfx_host.h"

using namespace ps2;
using spades::client::Player;

namespace {
	int failures = 0;

	/** Only remembers what was played. */
	class LogAudio : public Audio {
	public:
		struct Entry {
			SoundId id;
			float gain, pan;
		};
		std::vector<Entry> log;

		bool Has(SoundId first, SoundId last) const {
			return std::any_of(log.begin(), log.end(), [&](const Entry &e) {
				return e.id >= first && e.id <= last && e.gain > 0.05f;
			});
		}
		bool Has(SoundId id) const { return Has(id, id); }

	protected:
		void Start(SoundId id, float gain, float pan) override { log.push_back({id, gain, pan}); }
	};

	std::vector<unsigned char> ReadFile(const char *path) {
		std::vector<unsigned char> data;
		if (FILE *f = std::fopen(path, "rb")) {
			for (int c; (c = std::fgetc(f)) != EOF;)
				data.push_back(static_cast<unsigned char>(c));
			std::fclose(f);
		}
		return data;
	}

	void Check(bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			failures++;
	}

	struct Session {
		LogAudio audio;
		HostGfx gfx;
		std::string out;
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
		void Stick(float rx, float ry, float seconds) {
			PadState pad;
			pad.rx = rx;
			pad.ry = ry;
			Run(pad, seconds);
		}
		void Save(const char *name) {
			gfx.Clear();
			game->Render(gfx, 320);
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
				Tap(ButtonR2);
			Idle(0.6f);
			return P().GetTool() == tool;
		}
	};
} // namespace

int main(int argc, char **argv) {
	if (argc != 4) {
		std::fprintf(stderr, "usage: host <map.vxl> <assets.bin> <out-dir>\n");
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
	s.game.reset(new Game(vxl.data(), vxl.size(), assets, s.audio));

	// --- moving -----------------------------------------------------------------
	s.Idle(2.f);
	s.Save("spawn");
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
	walk.buttons = ButtonL3;
	s.Run(walk, 0.7f);
	s.Save("sprint");
	s.audio.log.clear();
	walk.buttons |= ButtonR1;
	s.Run(walk, 0.8f);
	Check(!s.audio.Has(SoundId::RifleFire), "no shooting while sprinting");
	Check(s.audio.Has(SoundId::Run1, SoundId::Run12), "sprinting has its own footsteps");
	s.Tap(ButtonStart);
	s.Idle(1.5f);

	// --- guns -------------------------------------------------------------------
	s.audio.log.clear();
	int ammo = s.P().GetWeapon().GetAmmo();
	float pitchBefore = s.P().GetFront().z;
	s.Hold(ButtonR1, 0.05f);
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
	s.Hold(ButtonL1, 0.6f);
	s.Save("rifle_aim");

	s.Tap(ButtonRight);
	s.Idle(0.8f);
	Check(s.P().GetWeaponType() == SMG_WEAPON, "d-pad switches to the SMG");
	s.Save("smg");
	ammo = s.P().GetWeapon().GetAmmo();
	s.Hold(ButtonR1, 0.5f);
	Check(s.P().GetWeapon().GetAmmo() <= ammo - 4, "the SMG fires automatically");
	s.Hold(ButtonL1, 0.6f);
	s.Save("smg_aim");
	s.Tap(ButtonRight);
	s.Idle(0.8f);
	Check(s.P().GetWeaponType() == SHOTGUN_WEAPON, "d-pad switches to the shotgun");
	s.Save("shotgun");
	ammo = s.P().GetWeapon().GetAmmo();
	for (int i = 0; i < 3; i++) {
		s.Hold(ButtonR1, 0.05f);
		s.Idle(1.1f);
	}
	Check(s.P().GetWeapon().GetAmmo() == ammo - 3, "the shotgun fires three shells");
	s.Tap(ButtonSquare);
	s.Idle(3.5f);
	Check(s.P().GetWeapon().GetAmmo() == ammo && !s.P().IsAwaitingReloadCompletion(),
	      "the shotgun reloads shell by shell");
	s.Hold(ButtonL1, 0.6f);
	s.Save("shotgun_aim");
	s.Tap(ButtonRight);
	s.Idle(0.8f);

	// --- spade ------------------------------------------------------------------
	s.audio.log.clear();
	Check(s.WaitForTool(Player::ToolSpade), "R2 reaches the spade");
	Check(s.audio.Has(SoundId::SpadeRaise), "taking out the spade is heard");
	s.Stick(0.f, 1.f, 0.45f);
	s.Save("spade");
	int before = s.CountSolid();
	s.Hold(ButtonR1, 0.3f);
	s.Save("spade_hit");
	s.Hold(ButtonR1, 0.9f);
	s.Idle(0.05f);
	s.Save("spade_fragments");
	int after = s.CountSolid();
	std::printf("     solid blocks nearby: %d -> %d\n", before, after);
	Check(after < before, "R1 with the spade removes blocks");
	Check(s.audio.Has(SoundId::SpadeHitBlock) && s.audio.Has(SoundId::BlockDestroy),
	      "digging is heard");
	s.Stick(1.f, 0.f, 0.5f);
	before = s.CountSolid();
	s.Hold(ButtonL1, 0.7f);
	s.Save("spade_dig");
	s.Hold(ButtonL1, 0.9f);
	s.Idle(0.3f);
	after = s.CountSolid();
	Check(after < before, "L1 with the spade digs a column");

	// --- blocks -----------------------------------------------------------------
	s.Stick(1.f, 0.f, 0.5f); // to untouched ground a couple of blocks ahead
	while (s.P().GetFront().z < 0.7f)
		s.Stick(0.f, 0.5f, 1.f / 60.f);
	while (s.P().GetFront().z > 0.75f)
		s.Stick(0.f, -0.5f, 1.f / 60.f);
	s.audio.log.clear();
	s.Tap(ButtonTriangle);
	s.Tap(ButtonRight);
	s.Tap(ButtonDown);
	Check(s.P().GetTool() == Player::ToolBlock, "triangle selects the block tool");
	s.Idle(0.8f);
	s.Save("block");
	before = s.CountSolid();
	int blocks = s.P().GetNumBlocks();
	s.Hold(ButtonR1, 0.1f);
	s.Idle(0.6f);
	after = s.CountSolid();
	Check(after == before + 1 && s.P().GetNumBlocks() == blocks - 1, "R1 places one block");
	Check(s.audio.Has(SoundId::Build), "building is heard");
	s.Save("built");
	s.Tap(ButtonSquare);

	while (!s.P().IsBlockCursorActive())
		s.Stick(0.5f, 0.f, 1.f / 60.f);
	before = s.CountSolid();
	blocks = s.P().GetNumBlocks();
	{
		PadState pad;
		pad.buttons = ButtonL1;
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
	      "holding L1 builds a line");
	s.Save("line_built");

	// --- grenades ---------------------------------------------------------------
	s.audio.log.clear();
	Check(s.WaitForTool(Player::ToolGrenade), "R2 reaches the grenade");
	s.Tap(ButtonStart);
	s.WaitForTool(Player::ToolGrenade);
	s.Save("grenade");
	int grenades = s.P().GetNumGrenades();
	s.Hold(ButtonR1, 0.3f);
	s.Idle(0.25f);
	s.Save("grenade_thrown");
	Check(s.P().GetNumGrenades() == grenades - 1, "R1 throws a grenade");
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
	s.Tap(ButtonStart);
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
	s.Hold(ButtonR1, 1.5f);
	s.Idle(2.f);
	Check(!s.P().IsAlive(), "standing on a grenade kills");
	s.Save("dead");
	s.Idle(4.f);
	Check(s.P().IsAlive() && s.P().GetHealth() == 100, "the player comes back");

	// --- the view -------------------------------------------------------------------
	s.Stick(0.f, 1.f, 2.f);
	s.Save("look_down");
	s.Stick(0.f, -1.f, 4.f);
	s.Save("look_up");
	s.Tap(ButtonStart);
	s.Idle(1.f);
	s.Tap(ButtonSelect);
	s.Save("help");

	// --- shake everything -------------------------------------------------------------
	std::srand(1);
	PadState pad;
	bool drawn = true;
	for (int i = 0; i < 60 * 60; i++) {
		if (i % 15 == 0) {
			pad.buttons = (std::rand() & 0xffff) & (std::rand() & 0xffff) &
			              ~(uint32_t)(i % 900 ? ButtonStart : 0);
			pad.lx = (std::rand() % 201 - 100) / 100.f;
			pad.ly = (std::rand() % 201 - 100) / 100.f;
			pad.rx = (std::rand() % 201 - 100) / 100.f;
			pad.ry = (std::rand() % 201 - 100) / 100.f;
		}
		s.game->Update(1.f / 60.f, pad);
		if (i % 60 == 0) {
			s.gfx.Clear();
			s.game->Render(s.gfx, 208);
			// The world fills the screen: nothing may stay in the clear colour. The
			// centre column is free of the display's pictures except the sight.
			for (int y = 0; y < HostGfx::Height; y++)
				if (s.gfx.At(HostGfx::Width / 3, y) == 0x80000000U)
					drawn = false;
		}
	}
	Check(drawn, "a minute of random input draws full pictures");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
