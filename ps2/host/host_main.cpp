// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Runs the same game and renderer on a PC, so they can be checked without a
// console: `make -C ps2 host && ps2/build/host <map.vxl> <out-dir>`.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <Client/GameMap.h>
#include <Client/Player.h>

#include "../src/game.h"

using namespace ps2;
using spades::client::Player;

namespace {
	std::vector<uint32_t> frame(FrameSize);
	int failures = 0;

	void Save(const std::string &path) {
		FILE *f = std::fopen(path.c_str(), "wb");
		std::fprintf(f, "P6\n%d %d\n255\n", ScreenW, ScreenH);
		for (int y = 0; y < ScreenH; y++)
			for (int x = 0; x < ScreenW; x++) {
				uint32_t p = frame[x * ScreenH + y];
				unsigned char rgb[3] = {static_cast<unsigned char>(p),
				                        static_cast<unsigned char>(p >> 8),
				                        static_cast<unsigned char>(p >> 16)};
				std::fwrite(rgb, 1, 3, f);
			}
		std::fclose(f);
	}

	void Run(Game &game, const PadState &pad, float seconds) {
		for (int i = 0; i < static_cast<int>(seconds * 60.f + 0.5f); i++)
			game.Update(1.f / 60.f, pad);
	}

	void Tap(Game &game, uint32_t button) {
		PadState pad;
		pad.buttons = button;
		Run(game, pad, 0.05f);
		Run(game, PadState(), 0.05f);
	}

	void Check(bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			failures++;
	}

	int CountSolid(Game &game, int cx, int cy) {
		int n = 0;
		for (int x = cx - 8; x <= cx + 8; x++)
			for (int y = cy - 8; y <= cy + 8; y++)
				for (int z = 0; z < 64; z++)
					n += game.GetWorld().GetMap()->IsSolid(x, y, z);
		return n;
	}
} // namespace

int main(int argc, char **argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: host <map.vxl> <out-dir>\n");
		return 2;
	}
	std::vector<unsigned char> vxl;
	if (FILE *f = std::fopen(argv[1], "rb")) {
		for (int c; (c = std::fgetc(f)) != EOF;)
			vxl.push_back(static_cast<unsigned char>(c));
		std::fclose(f);
	}
	const std::string out = argv[2];

	Game game(vxl.data(), vxl.size());
	PadState idle;
	Run(game, idle, 2.f);
	game.Render(frame.data());
	Save(out + "/spawn.ppm");

	Player &p = game.GetPlayer();
	auto where = [&] {
		auto v = p.GetPosition();
		std::printf("     player at %.2f %.2f %.2f\n", v.x, v.y, v.z);
		return v;
	};

	auto start = where();
	Check(p.IsOnGroundOrWade(), "player settles on the ground");

	PadState jump;
	jump.buttons = ButtonCross;
	Run(game, jump, 0.2f);
	Check(where().z < start.z - 0.5f, "cross jumps");
	Run(game, idle, 1.5f);

	PadState walk;
	walk.ly = -1.f;
	start = where();
	Run(game, walk, 1.f);
	auto moved = where();
	Check(std::hypot(moved.x - start.x, moved.y - start.y) > 1.f, "left stick walks");
	Run(game, idle, 0.5f);

	// look down and dig
	PadState look;
	look.ry = 1.f;
	Run(game, look, 0.45f);
	game.Render(frame.data());
	Save(out + "/look_down.ppm");

	int before = CountSolid(game, (int)p.GetPosition().x, (int)p.GetPosition().y);
	PadState use;
	use.buttons = ButtonR1;
	Run(game, use, 1.2f);
	Run(game, idle, 0.3f);
	int after = CountSolid(game, (int)p.GetPosition().x, (int)p.GetPosition().y);
	std::printf("     solid blocks nearby: %d -> %d\n", before, after);
	Check(after < before, "R1 with the spade removes blocks");

	// turn to untouched ground before each of the next two steps
	PadState turn;
	turn.rx = 1.f;
	Run(game, turn, 0.5f);
	PadState dig;
	dig.buttons = ButtonL1;
	before = after;
	Run(game, dig, 1.6f);
	Run(game, idle, 0.3f);
	after = CountSolid(game, (int)p.GetPosition().x, (int)p.GetPosition().y);
	std::printf("     solid blocks nearby: %d -> %d\n", before, after);
	Check(after < before, "L1 with the spade digs a column");
	game.Render(frame.data());
	Save(out + "/dug.ppm");

	Run(game, turn, 0.5f);
	PadState raise;
	raise.ry = -1.f;
	Run(game, raise, 0.15f); // aim a couple of blocks ahead, clear of our own feet
	Tap(game, ButtonTriangle);
	Tap(game, ButtonRight);
	Tap(game, ButtonDown);
	Check(p.GetTool() == Player::ToolBlock, "triangle selects the block tool");
	Run(game, idle, 0.6f);
	before = CountSolid(game, (int)p.GetPosition().x, (int)p.GetPosition().y);
	int blocks = p.GetNumBlocks();
	Run(game, use, 0.1f);
	Run(game, idle, 0.6f);
	after = CountSolid(game, (int)p.GetPosition().x, (int)p.GetPosition().y);
	std::printf("     solid blocks nearby: %d -> %d, held %d -> %d\n", before, after, blocks,
	            p.GetNumBlocks());
	Check(after == before + 1 && p.GetNumBlocks() == blocks - 1, "R1 places one block");
	game.Render(frame.data());
	Save(out + "/built.ppm");

	Tap(game, ButtonR2);
	Check(p.GetTool() == Player::ToolWeapon, "R2 moves on to the rifle");
	Run(game, idle, 0.5f);
	Run(game, use, 0.1f);
	Run(game, idle, 0.5f);
	game.Render(frame.data());
	Save(out + "/rifle.ppm");

	Tap(game, ButtonR2);
	Check(p.GetTool() == Player::ToolGrenade, "R2 moves on to the grenade");
	Run(game, idle, 0.6f);
	Tap(game, ButtonStart);
	Run(game, idle, 1.f);
	Player &fresh = game.GetPlayer();
	Check(fresh.GetTool() == Player::ToolSpade && fresh.GetNumBlocks() == 50,
	      "start respawns with a full kit");

	// a grenade dropped at our feet blows a hole
	Tap(game, ButtonR2);
	Tap(game, ButtonR2);
	Tap(game, ButtonR2);
	Check(game.GetPlayer().GetTool() == Player::ToolGrenade, "grenade selected again");
	Run(game, idle, 0.6f);
	PadState down;
	down.ry = 1.f;
	Run(game, down, 0.5f);
	int cx = (int)fresh.GetPosition().x, cy = (int)fresh.GetPosition().y;
	before = CountSolid(game, cx, cy);
	PadState pin;
	pin.buttons = ButtonR1;
	Run(game, pin, 0.5f);
	Run(game, idle, 4.f);
	after = CountSolid(game, cx, cy);
	std::printf("     solid blocks nearby: %d -> %d\n", before, after);
	Check(after < before, "a grenade destroys blocks");

	// a tower with a ledge falls when its foot is removed
	{
		auto &world = game.GetWorld();
		const auto &map = world.GetMap();
		const int x = 200, y = 200;
		int ground = 0;
		while (!map->IsSolid(x, y, ground) || !map->IsSolid(x + 1, y, ground))
			ground++;
		const auto red = spades::IntVector3::Make(255, 0, 0);
		for (int i = 1; i <= 4; i++)
			world.CreateBlock(spades::IntVector3::Make(x, y, ground - i), red);
		world.CreateBlock(spades::IntVector3::Make(x + 1, y, ground - 4), red);
		Run(game, idle, 0.1f);
		Check(map->IsSolid(x + 1, y, ground - 4) &&
		        (map->GetColor(x + 1, y, ground - 4) & 0xffffff) == 0x0000ff,
		      "built blocks keep their colour");
		std::vector<spades::IntVector3> foot{spades::IntVector3::Make(x, y, ground - 2)};
		world.DestroyBlock(foot);
		Run(game, idle, 0.1f);
		Check(!map->IsSolid(x, y, ground - 3) && !map->IsSolid(x, y, ground - 4) &&
		        !map->IsSolid(x + 1, y, ground - 4),
		      "blocks left hanging fall");
		Check(map->IsSolid(x, y, ground - 1) && map->IsSolid(x, y, ground),
		      "blocks still standing stay");
	}

	Tap(game, ButtonSelect);
	game.Render(frame.data());
	Save(out + "/help.ppm");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
