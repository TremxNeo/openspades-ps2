// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "offline_game.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/GameProperties.h>
#include <Client/Grenade.h>
#include <Client/Player.h>
#include <Client/Weapon.h>
#include <Core/MemoryStream.h>

#include "tint.h"

using spades::Handle;
using spades::IntVector3;
using spades::MakeVector3;
using spades::SampleRandomInt;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Grenade;
using spades::client::Player;
using spades::client::Weapon;
using spades::client::World;

namespace ps2 {
	namespace {
		// a ledge above the river, facing the southern mountain
		constexpr float SpawnX = 260.5f, SpawnY = 300.5f, SpawnYaw = 1.25f, SpawnPitch = 0.15f;
		constexpr float RespawnTime = 5.f;
	} // namespace

	OfflineGame::OfflineGame(const unsigned char *vxl, std::size_t size, Settings &settings,
	                         const Assets &assets, Audio &audio)
	    : Game(Menu::Context::Offline, settings, assets, audio),
	      blastPosition(MakeVector3(0, 0, 0)) {
		hudState.hint = "Select: controls   Start: menu";
		auto properties =
		  std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075);
		std::unique_ptr<World> world(new World(properties));

		spades::MemoryStream stream(reinterpret_cast<const char *>(vxl), size);
		Handle<GameMap> map{GameMap::Load(&stream), false};
		TintGreyMap(*map);
		world->SetMap(map);
		world->SetFogColor(IntVector3::Make(128, 232, 255));
		world->GetTeam(0).color = IntVector3::Make(0, 0, 255);
		world->GetTeam(1).color = IntVector3::Make(0, 255, 0);
		world->GetPlayerPersistent(0).name = settings.name;
		ReplaceWorld(std::move(world));
		PrepareWorld();
		Spawn();
	}

	void OfflineGame::Spawn() {
		const Handle<GameMap> &map = world->GetMap();

		// highest ground at the spawn column (z grows downwards)
		int ground = 0;
		while (ground < 62 && !map->IsSolid((int)SpawnX, (int)SpawnY, ground))
			ground++;

		settings.gun = settings.nextGun;
		std::unique_ptr<Player> player(new Player(
		  *world, 0, Settings::Guns[settings.gun], 0,
		  MakeVector3(SpawnX, SpawnY, ground - 2.4f), world->GetTeam(0).color));
		player->SetOrientation(MakeVector3(cosf(SpawnYaw) * cosf(SpawnPitch),
		                                   sinf(SpawnYaw) * cosf(SpawnPitch), sinf(SpawnPitch)));
		player->SetTool(Player::ToolWeapon);
		world->SetPlayer(0, std::move(player));
		world->SetLocalPlayerIndex(0);
		PlayerAppeared();
		fallDamage = blastDamage = 0;
	}

	void OfflineGame::HandleMenu(Menu::Action action) {
		switch (action) {
			case Menu::Action::Respawn: Spawn(); break;
			case Menu::Action::ButtonList: hudState.showHelp = true; break;
			case Menu::Action::Leave: request = Request::Leave; break;
			case Menu::Action::EditName: request = Request::EditName; break;
			case Menu::Action::Save: request = Request::SaveSettings; break;
			default: break;
		}
	}

	void OfflineGame::HandleWaiting(uint32_t pressed) {
		if (pressed & (ButtonLeft | ButtonRight))
			settings.ChooseGun((pressed & ButtonRight) ? 1 : -1);
	}

	void OfflineGame::StepWorld(float dt) {
		if (!IsAlive() && deadTime > RespawnTime)
			Spawn();
		hudState.respawnTime = std::max(RespawnTime - deadTime, 0.f);

		Player &player = GetPlayer();
		fallSpeed = (player.GetVelocity().z + dt) / (1.f + dt);
		world->Advance(dt);

		// a shotgun reload that was cut short by a shot is over as well
		Weapon &weapon = player.GetWeapon();
		if (player.IsAwaitingReloadCompletion() && !weapon.IsReloading())
			player.ReloadDone(weapon.GetAmmo(), weapon.GetStock());

		if (fallDamage > 0)
			Hurt(fallDamage, KillTypeFall, MakeVector3(0, 0, 0));
		if (blastDamage > 0)
			Hurt(blastDamage, KillTypeGrenade, blastPosition);
		fallDamage = blastDamage = 0;
	}

	void OfflineGame::Hurt(int damage, KillType type, Vector3 source) {
		Player &player = GetPlayer();
		if (!player.IsAlive())
			return;
		const int health = player.GetHealth() - damage;
		audio.PlayLocal(static_cast<SoundId>(static_cast<int>(SoundId::FleshLocal1) +
		                                     SampleRandomInt(0, 3)));
		player.SetHP(std::max(health, 0), type == KillTypeFall ? HurtTypeFall : HurtTypeWeapon,
		             source);
		if (health <= 0)
			player.KilledBy(type, player, static_cast<int>(RespawnTime));
	}

	void OfflineGame::PlayerLanded(Player &p, bool hurt) {
		Game::PlayerLanded(p, hurt);
		if (hurt) {
			const float excess = fallSpeed - FALL_DAMAGE_VELOCITY;
			fallDamage = static_cast<int>(excess * excess * FALL_DAMAGE_SCALAR);
		}
	}

	void OfflineGame::PlayerReloadedWeapon(Player &player) {
		Game::PlayerReloadedWeapon(player);
		// Online, the server counts the ammunition. The shotgun has counted its shells already.
		Weapon &weapon = player.GetWeapon();
		int ammo = weapon.GetAmmo(), stock = weapon.GetStock();
		if (!weapon.IsReloadSlow()) {
			const int added = std::min(weapon.GetClipSize() - ammo, stock);
			ammo += added;
			stock -= added;
		}
		player.ReloadDone(ammo, stock);
	}

	void OfflineGame::GrenadeExploded(const Grenade &grenade) {
		Game::GrenadeExploded(grenade);
		const Vector3 p = grenade.GetPosition();
		if (p.z <= 63.f) {
			const IntVector3 center = p.Floor();
			std::vector<IntVector3> cells;
			for (int x = -1; x <= 1; x++)
				for (int y = -1; y <= 1; y++)
					for (int z = -1; z <= 1; z++) {
						cells.push_back(
						  IntVector3::Make(center.x + x, center.y + y, center.z + z));
						if (SampleRandomInt(0, 2) == 0)
							Fragments(cells.back());
					}
			world->DestroyBlock(cells);
		}

		// the 0.75 server's rule
		Player &player = GetPlayer();
		const Vector3 d = player.GetPosition() - p;
		if (fabsf(d.x) < 16.f && fabsf(d.y) < 16.f && fabsf(d.z) < 16.f &&
		    effects->IsVisible(p, player.GetEye())) {
			const float squared = d.GetPoweredLength();
			const int damage = squared < 41.f ? 100 : static_cast<int>(4096.f / squared);
			if (damage > blastDamage) {
				blastDamage = damage;
				blastPosition = p;
			}
		}
	}

	void OfflineGame::LocalPlayerBlockAction(IntVector3 pos, BlockActionType type) {
		Player &player = GetPlayer();
		const Handle<GameMap> &map = world->GetMap();
		std::vector<IntVector3> cells;

		switch (type) {
			case BlockActionCreate: {
				const bool replace = map->IsSolidWrapped(pos.x, pos.y, pos.z);
				world->CreateBlock(pos, player.GetBlockColor());
				if (!replace)
					player.UsedBlocks(1);
				audio.Play(SoundId::Build, player.GetEye() + player.GetFront());
				return;
			}
			case BlockActionTool:
				cells.push_back(pos);
				if (player.GetTool() == Player::ToolSpade)
					player.GotBlock();
				break;
			case BlockActionDig:
				for (int z = -1; z <= 1; z++)
					cells.push_back(IntVector3::Make(pos.x, pos.y, pos.z + z));
				break;
			default: return;
		}

		audio.Play(SoundId::BlockDestroy, MakeVector3(pos) + .5f);
		for (const IntVector3 &c : cells)
			Fragments(c);
		world->DestroyBlock(cells);
	}

	void OfflineGame::LocalPlayerCreatedLineBlock(IntVector3 from, IntVector3 to) {
		Player &player = GetPlayer();
		std::vector<IntVector3> cells = world->CubeLine(from, to, 50);
		for (const IntVector3 &c : cells)
			if (!world->GetMap()->IsSolid(c.x, c.y, c.z))
				world->CreateBlock(c, player.GetBlockColor());
		player.UsedBlocks(static_cast<int>(cells.size()));
		audio.Play(SoundId::Build, player.GetEye() + player.GetFront());
	}
} // namespace ps2
