// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "game.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/GameProperties.h>
#include <Client/Grenade.h>
#include <Client/Player.h>
#include <Client/Weapon.h>
#include <Core/MemoryStream.h>

#include "hud.h"

using spades::Handle;
using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Grenade;
using spades::client::Player;
using spades::client::PlayerInput;
using spades::client::Weapon;
using spades::client::WeaponInput;
using spades::client::World;

namespace ps2 {
	namespace {
		constexpr float MaxPitch = 1.25f; // about 72 degrees
		// a ledge above the river, facing the southern mountain
		constexpr float SpawnX = 260.5f, SpawnY = 300.5f, SpawnYaw = 1.25f;

		float Curve(float v) {
			const float deadZone = 0.18f;
			float m = fabsf(v);
			if (m < deadZone)
				return 0.f;
			m = (m - deadZone) / (1.f - deadZone);
			if (m > 1.f)
				m = 1.f;
			return v < 0.f ? -m * m : m * m;
		}

		/** The 64 colours of OpenSpades' PaletteView: 8 hues with 8 shades each. */
		IntVector3 PaletteColor(int index) {
			static const int hues[8][3] = {{128, 128, 128}, {256, 0, 0},   {256, 128, 0},
			                               {256, 256, 0},   {0, 256, 0},   {0, 256, 256},
			                               {0, 0, 256},     {256, 0, 256}};
			const int *hue = hues[index / 8];
			const int shade = index % 8;
			int c[3];
			for (int i = 0; i < 3; i++) {
				if (shade < 4)
					c[i] = hue[i] * (shade * 2 + 1) / 8 - 1;
				else
					c[i] = hue[i] + (256 - hue[i]) * ((shade - 4) * 2 + 1) / 8 - 1;
				if (c[i] < 0)
					c[i] = 0;
			}
			return IntVector3::Make(c[0], c[1], c[2]);
		}
		/**
		 * The bundled map is OpenSpades' title screen backdrop, painted in greys.
		 * Colour its surface by height and keep the painted light and shade.
		 */
		void TintGreyMap(GameMap &map) {
			for (int y = 0; y < map.Height(); y++)
				for (int x = 0; x < map.Width(); x++) {
					const uint64_t solid = map.GetSolidMapWrapped(x, y);
					const uint64_t buried = map.GetSolidMapWrapped(x - 1, y) &
					                        map.GetSolidMapWrapped(x + 1, y) &
					                        map.GetSolidMapWrapped(x, y - 1) &
					                        map.GetSolidMapWrapped(x, y + 1) & (solid << 1) &
					                        ((solid >> 1) | (1ULL << 63));
					uint64_t open = solid & ~buried;
					if (open & (1ULL << 62))
						open &= ~(1ULL << 63); // the bottom layer is only visible as water
					for (int z = 0; open; z++, open >>= 1) {
						if (!(open & 1))
							continue;
						const uint32_t old = map.GetColor(x, y, z);
						const int light =
						  ((old & 0xff) + ((old >> 8) & 0xff) + ((old >> 16) & 0xff)) / 3;
						int r, g, b;
						if (z == 63) { r = 45; g = 100; b = 165; }      // water
						else if (z >= 61) { r = 180; g = 160; b = 105; } // shore
						else if (z >= 46) { r = 90; g = 145; b = 55; }   // grass
						else if (z >= 33) { r = 70; g = 115; b = 50; }   // upland
						else if (z >= 26) { r = 135; g = 115; b = 90; }  // rock
						else { r = 220; g = 228; b = 235; }              // snow
						r = r * (light + 40) / 140;
						g = g * (light + 40) / 140;
						b = b * (light + 40) / 140;
						if (r > 255) r = 255;
						if (g > 255) g = 255;
						if (b > 255) b = 255;
						map.Set(x, y, z, true, (old & 0xff000000U) | (b << 16) | (g << 8) | r, true);
					}
				}
		}
	} // namespace

	Game::Game(const unsigned char *vxl, std::size_t size) {
		auto properties =
		  std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075);
		world.reset(new World(properties));

		spades::MemoryStream stream(reinterpret_cast<const char *>(vxl), size);
		Handle<GameMap> map{GameMap::Load(&stream), false};
		TintGreyMap(*map);
		for (int y = 0; y < map->Height(); y++)
			for (int x = 0; x < map->Width(); x++)
				for (int z = 0; z < topZ; z++)
					if (map->IsSolid(x, y, z))
						topZ = z;
		world->SetMap(map);
		world->SetFogColor(IntVector3::Make(128, 232, 255));
		world->GetTeam(0).color = IntVector3::Make(0, 0, 255);
		world->GetTeam(1).color = IntVector3::Make(0, 255, 0);
		world->GetPlayerPersistent(0).name = "PS2";
		world->SetListener(this);

		Spawn();
	}

	Game::~Game() { world->SetListener(nullptr); }

	Player &Game::GetPlayer() { return world->GetLocalPlayer().value(); }

	void Game::Spawn() {
		const Handle<GameMap> &map = world->GetMap();

		// highest ground at the spawn column (z grows downwards)
		int ground = 0;
		while (ground < 62 && !map->IsSolid((int)SpawnX, (int)SpawnY, ground))
			ground++;

		std::unique_ptr<Player> player(
		  new Player(*world, 0, RIFLE_WEAPON, 0,
		             MakeVector3(SpawnX, SpawnY, ground - 2.4f), world->GetTeam(0).color));
		world->SetPlayer(0, std::move(player));
		world->SetLocalPlayerIndex(0);

		yaw = SpawnYaw;
		pitch = 0.15f;
		GetPlayer().SetTool(Player::ToolSpade);
		SelectColor(paletteIndex);
	}

	void Game::SelectColor(int index) {
		paletteIndex = index & 63;
		GetPlayer().SetHeldBlockColor(PaletteColor(paletteIndex));
	}

	void Game::ShowMessage(const char *text) {
		message = text;
		messageTime = 2.f;
	}

	void Game::Update(float dt, const PadState &pad) {
		const uint32_t held = pad.buttons;
		const uint32_t pressed = held & ~previousButtons;
		previousButtons = held;
		padConnected = pad.connected;

		if (pressed & ButtonStart)
			Spawn();
		if (pressed & ButtonSelect)
			help = !help;

		Player &player = GetPlayer();

		yaw += Curve(pad.rx) * 3.2f * dt;
		pitch += Curve(pad.ry) * 2.2f * dt;
		if (pitch > MaxPitch)
			pitch = MaxPitch;
		if (pitch < -MaxPitch)
			pitch = -MaxPitch;
		player.SetOrientation(
		  MakeVector3(cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)));

		// colour palette, laid out like the desktop one
		if (pressed & ButtonLeft)
			SelectColor(paletteIndex + 63);
		if (pressed & ButtonRight)
			SelectColor(paletteIndex + 1);
		if (pressed & ButtonUp)
			SelectColor(paletteIndex + 56);
		if (pressed & ButtonDown)
			SelectColor(paletteIndex + 8);

		if (pressed & (ButtonR2 | ButtonL2)) {
			const int step = (pressed & ButtonR2) ? 1 : 3;
			int tool = player.GetTool();
			for (int i = 0; i < 4; i++) {
				tool = (tool + step) % 4;
				if (player.IsToolSelectable(static_cast<Player::ToolType>(tool)))
					break;
			}
			player.SetTool(static_cast<Player::ToolType>(tool));
		}
		if (pressed & ButtonTriangle)
			player.SetTool(player.GetTool() == Player::ToolSpade ? Player::ToolBlock
			                                                     : Player::ToolSpade);
		if (pressed & ButtonSquare) {
			if (player.GetTool() == Player::ToolWeapon) {
				player.Reload();
			} else if (player.GetTool() == Player::ToolBlock) {
				const Handle<GameMap> &map = world->GetMap();
				auto hit = map->CastRay2(player.GetEye(), player.GetFront(), 128);
				if (hit.hit) {
					uint32_t c = map->GetColorWrapped(hit.hitBlock.x, hit.hitBlock.y,
					                                  hit.hitBlock.z);
					player.SetHeldBlockColor(
					  IntVector3::Make(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff));
				}
			}
		}

		PlayerInput input;
		input.moveForward = pad.ly < -0.35f;
		input.moveBackward = pad.ly > 0.35f;
		input.moveLeft = pad.lx < -0.35f;
		input.moveRight = pad.lx > 0.35f;
		input.jump = (held & ButtonCross) != 0;
		input.crouch = (held & ButtonCircle) != 0;
		input.sneak = (held & ButtonR3) != 0;
		input.sprint = (held & ButtonL3) != 0;
		player.SetInput(input);

		WeaponInput weapon;
		weapon.primary = (held & ButtonR1) != 0;
		weapon.secondary = (held & ButtonL1) != 0;
		player.SetWeaponInput(weapon);

		world->Advance(dt);

		if (messageTime > 0.f)
			messageTime -= dt;
		if (flash > 0.f)
			flash -= dt;
		if (helpHint > 0.f)
			helpHint -= dt;
	}

	void Game::PlayerFiredWeapon(Player &) { flash = 0.05f; }

	void Game::LocalPlayerBlockAction(IntVector3 pos, BlockActionType type) {
		Player &player = GetPlayer();
		std::vector<IntVector3> cells;

		switch (type) {
			case BlockActionCreate: {
				const bool replace = world->GetMap()->IsSolidWrapped(pos.x, pos.y, pos.z);
				world->CreateBlock(pos, player.GetBlockColor());
				if (pos.z < topZ)
					topZ = pos.z;
				if (!replace)
					player.UsedBlocks(1);
				break;
			}
			case BlockActionTool:
				cells.push_back(pos);
				world->DestroyBlock(cells);
				if (player.GetTool() == Player::ToolSpade)
					player.GotBlock();
				break;
			case BlockActionDig:
				for (int z = -1; z <= 1; z++)
					cells.push_back(IntVector3::Make(pos.x, pos.y, pos.z + z));
				world->DestroyBlock(cells);
				break;
			default: break;
		}
	}

	void Game::LocalPlayerCreatedLineBlock(IntVector3 from, IntVector3 to) {
		Player &player = GetPlayer();
		std::vector<IntVector3> cells = world->CubeLine(from, to, 50);
		for (const IntVector3 &c : cells)
			if (!world->GetMap()->IsSolid(c.x, c.y, c.z)) {
				world->CreateBlock(c, player.GetBlockColor());
				if (c.z < topZ)
					topZ = c.z;
			}
		player.UsedBlocks(static_cast<int>(cells.size()));
	}

	void Game::LocalPlayerBuildError(spades::client::BuildFailureReason reason) {
		ShowMessage(reason == spades::client::BuildFailureReason::InsufficientBlocks
		              ? "NOT ENOUGH BLOCKS"
		              : "CAN'T BUILD THERE");
	}

	void Game::GrenadeExploded(const Grenade &grenade) {
		const Vector3 p = grenade.GetPosition();
		if (p.z > 63.f)
			return; // splashed
		const IntVector3 center = p.Floor();
		std::vector<IntVector3> cells;
		for (int x = -1; x <= 1; x++)
			for (int y = -1; y <= 1; y++)
				for (int z = -1; z <= 1; z++)
					cells.push_back(
					  IntVector3::Make(center.x + x, center.y + y, center.z + z));
		world->DestroyBlock(cells);
		flash = 0.12f;
	}

	void Game::BlocksFell(std::vector<IntVector3>) { ShowMessage("BLOCKS FELL"); }

	void Game::Render(uint32_t *fb) {
		Player &player = GetPlayer();
		const Camera cam = Camera::Look(player.GetEye(), player.GetFront());

		RenderWorld(*world->GetMap(), cam, topZ, world->GetFogColor(), fb);

		for (const auto &grenade : world->GetAllGrenades()) {
			const Vector3 v = cam.ToView(grenade->GetPosition());
			if (v.z < 0.3f)
				continue;
			float sx, sy;
			cam.ViewToScreen(v, sx, sy);
			int size = static_cast<int>(40.f / v.z) + 2;
			if (size > 24)
				size = 24;
			FillRect(fb, static_cast<int>(sx) - size / 2, static_cast<int>(sy) - size / 2, size,
			         size, RGB(40, 60, 30));
		}

		DrawBlockOutlines(fb, cam);
		DrawHud(fb, cam);
	}

	void Game::DrawBlockOutlines(uint32_t *fb, const Camera &cam) {
		Player &player = GetPlayer();
		const Handle<GameMap> &map = world->GetMap();

		auto cube = [&](IntVector3 b, uint32_t color) {
			for (int i = 0; i < 8; i++)
				for (int axis = 1; axis < 8; axis <<= 1) {
					if (i & axis)
						continue;
					const int j = i | axis;
					DrawWorldLine(
					  fb, cam,
					  MakeVector3((float)(b.x + (i & 1)), (float)(b.y + ((i >> 1) & 1)),
					              (float)(b.z + ((i >> 2) & 1))),
					  MakeVector3((float)(b.x + (j & 1)), (float)(b.y + ((j >> 1) & 1)),
					              (float)(b.z + ((j >> 2) & 1))),
					  color);
				}
		};

		if (player.GetTool() == Player::ToolBlock) {
			if (player.IsBlockCursorDragging())
				cube(player.GetBlockCursorDragPos(), RGB(255, 255, 0));
			const IntVector3 c = player.GetBlockCursorPos();
			const IntVector3 held = player.GetBlockColor();
			if (player.IsBlockCursorActive())
				cube(c, RGB(held.x, held.y, held.z));
		} else if (player.GetTool() == Player::ToolSpade) {
			auto hit = map->CastRay2(player.GetEye(), player.GetFront(), 8);
			if (hit.hit && hit.hitBlock.z < 62 &&
			    player.BoxDistanceToBlock(hit.hitBlock + hit.normal) < 3.f)
				cube(hit.hitBlock, RGB(255, 255, 255));
		}
	}

	void Game::DrawHud(uint32_t *fb, const Camera &) {
		Player &player = GetPlayer();
		const uint32_t white = RGB(255, 255, 255);
		const int cx = ScreenW / 2, cy = ScreenH / 2;
		char text[48];

		// crosshair
		for (int i = 3; i < 7; i++) {
			PutPixel(fb, cx - i, cy, white);
			PutPixel(fb, cx + i, cy, white);
			PutPixel(fb, cx, cy - i, white);
			PutPixel(fb, cx, cy + i, white);
		}
		PutPixel(fb, cx, cy, white);

		if (flash > 0.f && player.GetTool() == Player::ToolWeapon)
			FillRect(fb, cx - 3, cy + 10, 7, 5, RGB(255, 220, 90));

		std::snprintf(text, sizeof(text), "FPS %d", fps);
		DrawText(fb, 14, 12, text, white);

		// bottom right: what you hold and how much of it is left
		switch (player.GetTool()) {
			case Player::ToolSpade: std::snprintf(text, sizeof(text), "SPADE"); break;
			case Player::ToolBlock:
				std::snprintf(text, sizeof(text), "BLOCK %d", player.GetNumBlocks());
				break;
			case Player::ToolWeapon: {
				Weapon &w = player.GetWeapon();
				std::snprintf(text, sizeof(text), "RIFLE %d / %d%s", w.GetAmmo(), w.GetStock(),
				              w.IsReloading() ? " RELOADING" : "");
				break;
			}
			case Player::ToolGrenade:
				std::snprintf(text, sizeof(text), "GRENADE %d", player.GetNumGrenades());
				break;
		}
		DrawText(fb, ScreenW - 14 - TextWidth(text), ScreenH - 20, text, white);

		// bottom left: the block colour
		const IntVector3 c = player.GetBlockColor();
		FillRect(fb, 13, ScreenH - 25, 14, 14, white);
		FillRect(fb, 14, ScreenH - 24, 12, 12, RGB(c.x, c.y, c.z));

		if (messageTime > 0.f && message)
			DrawText(fb, cx - TextWidth(message) / 2, cy + 24, message, white);
		if (!padConnected)
			DrawText(fb, cx - TextWidth("PLUG IN A CONTROLLER") / 2, cy - 30,
			         "PLUG IN A CONTROLLER", white);
		else if (helpHint > 0.f && !help)
			DrawText(fb, ScreenW - 14 - TextWidth("SELECT: CONTROLS"), 12, "SELECT: CONTROLS",
			         white);

		if (help) {
			static const char *const lines[] = {
			  "LEFT STICK    MOVE",
			  "RIGHT STICK   LOOK",
			  "CROSS         JUMP",
			  "CIRCLE        CROUCH",
			  "L3 / R3       SPRINT / SNEAK",
			  "R1            DIG, BUILD, SHOOT",
			  "L1            ALT ACTION",
			  "L2 / R2       CHANGE TOOL",
			  "TRIANGLE      SPADE / BLOCK",
			  "SQUARE        RELOAD / PICK COLOUR",
			  "D-PAD         BLOCK COLOUR",
			  "START         RESPAWN",
			};
			ShadeRect(fb, 36, 40, 248, 12 * 12 + 14);
			for (int i = 0; i < 12; i++)
				DrawText(fb, 48, 48 + i * 12, lines[i], white);
		}
	}
} // namespace ps2
