// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The controls, sounds and camera follow `Sources/Client/Client_Update.cpp`,
// `Client_Scene.cpp` and `Client_NetHandler.cpp`.

#include "game.h"

#include <algorithm>
#include <cmath>
#include <string>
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
using spades::Matrix4;
using spades::SampleRandomFloat;
using spades::SampleRandomInt;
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
		constexpr float MaxPitch = 1.5f; // about 86 degrees
		// a ledge above the river, facing the southern mountain
		constexpr float SpawnX = 260.5f, SpawnY = 300.5f, SpawnYaw = 1.25f;
		constexpr float RespawnTime = 3.f;

		float Curve(float v) {
			const float deadZone = 0.18f;
			float m = fabsf(v);
			if (m < deadZone)
				return 0.f;
			m = std::min((m - deadZone) / (1.f - deadZone), 1.f);
			return v < 0.f ? -m * m : m * m;
		}

		SoundParam Volume(float volume, float referenceDistance = 1.f) {
			SoundParam param;
			param.volume = volume;
			param.referenceDistance = referenceDistance;
			return param;
		}
	} // namespace

	Game::Game(const unsigned char *vxl, std::size_t size, const Assets &assets, Audio &audio)
	    : audio(audio), blastPosition(MakeVector3(0, 0, 0)) {
		auto properties =
		  std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075);
		world.reset(new World(properties));

		spades::MemoryStream stream(reinterpret_cast<const char *>(vxl), size);
		Handle<GameMap> map{GameMap::Load(&stream), false};
		TintGreyMap(*map);
		surface.reset(new SurfaceMap(*map));
		worldView.reset(new WorldView());
		effects.reset(new Effects(*map, *surface));
		hud.reset(new Hud(*surface));
		viewWeapon.reset(new ViewWeapon(assets, audio));
		grenadeModel.reset(new Model(assets.GetModel(ModelId::Grenade)));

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
		  new Player(*world, 0, weaponType, 0, MakeVector3(SpawnX, SpawnY, ground - 2.4f),
		             world->GetTeam(0).color));
		world->SetPlayer(0, std::move(player));
		world->SetLocalPlayerIndex(0);

		yaw = SpawnYaw;
		pitch = 0.15f;
		GetPlayer().SetOrientation(
		  MakeVector3(cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)));
		GetPlayer().SetTool(Player::ToolWeapon);
		SelectColor(paletteIndex);

		viewWeapon->Reset(GetPlayer());
		hud->Clear();
		fireVibration = muzzleFlash = deadTime = 0.f;
		fallDamage = blastDamage = 0;
	}

#pragma mark - Controls

	void Game::SelectColor(int index) {
		paletteIndex = index & 63;
		hudState.paletteIndex = paletteIndex;
		GetPlayer().SetHeldBlockColor(Hud::PaletteColor(paletteIndex));
	}

	void Game::SelectTool(int step) {
		Player &player = GetPlayer();
		int tool = player.GetTool();
		for (int i = 0; i < 4; i++) {
			tool = (tool + step) & 3;
			if (player.IsToolSelectable(static_cast<Player::ToolType>(tool)))
				break;
		}
		player.SetTool(static_cast<Player::ToolType>(tool));
	}

	void Game::SelectWeapon(int step) {
		static const WeaponType types[3] = {RIFLE_WEAPON, SMG_WEAPON, SHOTGUN_WEAPON};
		static const char *const names[3] = {"Rifle", "SMG", "Shotgun"};
		int i = weaponType == RIFLE_WEAPON ? 0 : weaponType == SMG_WEAPON ? 1 : 2;
		i = (i + step + 3) % 3;
		weaponType = types[i];
		GetPlayer().SetWeaponType(weaponType);
		GetPlayer().GetWeapon().Reset(); // fills it up
		viewWeapon->RaiseAgain();
		hud->ShowAlert(names[i], Hud::AlertType::Notice, 1.f);
	}

	bool Game::CanUseToolNow() {
		Player &player = GetPlayer();
		// not while or right after sprinting, nor while switching tools
		return player.IsAlive() && viewWeapon->GetSprintState() <= 0.f &&
		       !player.GetInput().sprint && !viewWeapon->IsChangingTool(player);
	}

	void Game::HandleInput(float dt, const PadState &pad, uint32_t pressed) {
		Player &player = GetPlayer();
		const uint32_t held = pad.buttons;

		// a magnified view turns more slowly
		const float turn = dt / viewWeapon->GetZoom(player);
		yaw += Curve(pad.rx) * 3.2f * turn;
		pitch += Curve(pad.ry) * 2.2f * turn;
		pitch = std::max(-MaxPitch, std::min(pitch, MaxPitch));
		player.SetOrientation(
		  MakeVector3(cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)));

		if (player.GetTool() == Player::ToolWeapon) {
			if (pressed & (ButtonLeft | ButtonUp))
				SelectWeapon(-1);
			if (pressed & (ButtonRight | ButtonDown))
				SelectWeapon(1);
		} else {
			// the palette, laid out like the desktop one
			if (pressed & ButtonLeft)
				SelectColor(paletteIndex + 63);
			if (pressed & ButtonRight)
				SelectColor(paletteIndex + 1);
			if (pressed & ButtonUp)
				SelectColor(paletteIndex + 56);
			if (pressed & ButtonDown)
				SelectColor(paletteIndex + 8);
		}

		if (pressed & ButtonR2)
			SelectTool(1);
		if (pressed & ButtonL2)
			SelectTool(3);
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
					const uint32_t c = map->GetColorWrapped(hit.hitBlock.x, hit.hitBlock.y,
					                                        hit.hitBlock.z);
					player.SetHeldBlockColor(
					  IntVector3::Make(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff));
					hudState.paletteIndex = -1;
				}
			}
		}

		PlayerInput input;
		input.moveForward = pad.ly < -0.35f;
		input.moveBackward = pad.ly > 0.35f;
		input.moveLeft = pad.lx < -0.35f;
		input.moveRight = pad.lx > 0.35f;
		input.jump = (held & ButtonCross) != 0 && player.IsOnGroundOrWade();
		input.crouch = (held & ButtonCircle) != 0;
		input.sneak = (held & ButtonR3) != 0;
		const Vector3 v = player.GetVelocity();
		input.sprint = (held & ButtonL3) != 0 && sqrtf(v.x * v.x + v.y * v.y) >= 0.1f;

		WeaponInput weapon;
		weapon.primary = (held & ButtonR1) != 0;
		weapon.secondary = (held & ButtonL1) != 0;
		if (!CanUseToolNow())
			weapon = WeaponInput();
		if (player.GetTool() == Player::ToolWeapon) {
			// all but the shotgun have to finish reloading first
			if (player.IsAwaitingReloadCompletion() && !player.GetWeapon().IsReloadSlow())
				weapon = WeaponInput();
			if (player.GetWeapon().GetAmmo() == 0) {
				if (weapon.primary && (pressed & ButtonR1))
					PlayerDryFiredWeapon(player);
				weapon.primary = false;
			}
		}

		player.SetInput(input);
		player.SetWeaponInput(weapon);

		// is the selected tool no longer usable (out of grenades)?
		if (!player.IsToolSelectable(player.GetTool())) {
			player.SetWeaponInput(WeaponInput());
			SelectTool(3);
		}

		// say how long the line of blocks is going to be
		if (player.GetTool() == Player::ToolBlock && player.GetWeaponInput().secondary &&
		    player.IsBlockCursorDragging()) {
			if (player.IsBlockCursorActive()) {
				const int n = static_cast<int>(
				  world->CubeLine(player.GetBlockCursorDragPos(), player.GetBlockCursorPos(), 256)
				    .size());
				hud->ShowAlert(std::to_string(n) + (n == 1 ? " block" : " blocks"),
				               n > player.GetNumBlocks() ? Hud::AlertType::Warning
				                                         : Hud::AlertType::Notice,
				               0.f);
			} else {
				hud->ShowAlert("-- blocks", Hud::AlertType::Warning, 0.f);
			}
		}
	}

	void Game::Update(float dt, const PadState &pad) {
		const uint32_t pressed = pad.buttons & ~previousButtons;
		previousButtons = pad.buttons;
		hudState.padConnected = pad.connected;

		if (pressed & ButtonStart)
			Spawn();
		if (pressed & ButtonSelect)
			hudState.showHelp = !hudState.showHelp;

		if (GetPlayer().IsAlive()) {
			HandleInput(dt, pad, pressed);
		} else {
			deadTime += dt;
			if (deadTime > RespawnTime)
				Spawn();
		}

		Player &player = GetPlayer();
		const Vector3 front = player.GetFront();
		fallSpeed = (player.GetVelocity().z + dt) / (1.f + dt);

		world->Advance(dt);

		// recoil turns the player
		const Vector3 newFront = player.GetFront();
		if (newFront.x != front.x || newFront.y != front.y || newFront.z != front.z) {
			yaw = atan2f(newFront.y, newFront.x);
			pitch = asinf(std::max(-1.f, std::min(newFront.z, 1.f)));
			pitch = std::max(-MaxPitch, std::min(pitch, MaxPitch));
		}

		// a shotgun reload that was cut short by a shot is over as well
		Weapon &weapon = player.GetWeapon();
		if (player.IsAwaitingReloadCompletion() && !weapon.IsReloading())
			player.ReloadDone(weapon.GetAmmo(), weapon.GetStock());

		if (fallDamage > 0)
			Hurt(fallDamage, KillTypeFall, MakeVector3(0, 0, 0));
		if (blastDamage > 0)
			Hurt(blastDamage, KillTypeGrenade, blastPosition);
		fallDamage = blastDamage = 0;

		viewWeapon->Update(dt, player);
		effects->Update(dt);
		hud->Update(dt);
		fireVibration = std::max(fireVibration - dt * 10.f, 0.f);
		muzzleFlash = std::max(muzzleFlash - dt, 0.f);
		audio.SetListener(player.GetEye(), player.GetRight());
	}

#pragma mark - What a server does

	void Game::Hurt(int damage, KillType type, Vector3 source) {
		Player &player = GetPlayer();
		if (!player.IsAlive())
			return;
		const int health = player.GetHealth() - damage;
		audio.PlayLocal(static_cast<SoundId>(static_cast<int>(SoundId::FleshLocal1) +
		                                     SampleRandomInt(0, 3)));
		player.SetHP(std::max(health, 0), type == KillTypeFall ? HurtTypeFall : HurtTypeWeapon,
		             source);
		if (health <= 0) {
			player.KilledBy(type, player, static_cast<int>(RespawnTime));
			deadTime = 0.f;
		}
	}

	uint32_t Game::GetBlockColor(IntVector3 b) {
		return world->GetMap()->GetColorWrapped(b.x, b.y, b.z) & 0xffffff;
	}

	void Game::LocalPlayerBlockAction(IntVector3 pos, BlockActionType type) {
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
			if (c.z >= 0 && c.z <= 61 && map->IsSolidWrapped(c.x, c.y, c.z))
				effects->BlockDestroyFragments(c, GetBlockColor(c));
		world->DestroyBlock(cells);
	}

	void Game::LocalPlayerCreatedLineBlock(IntVector3 from, IntVector3 to) {
		Player &player = GetPlayer();
		std::vector<IntVector3> cells = world->CubeLine(from, to, 50);
		for (const IntVector3 &c : cells)
			if (!world->GetMap()->IsSolid(c.x, c.y, c.z))
				world->CreateBlock(c, player.GetBlockColor());
		player.UsedBlocks(static_cast<int>(cells.size()));
		audio.Play(SoundId::Build, player.GetEye() + player.GetFront());
	}

	void Game::LocalPlayerBuildError(spades::client::BuildFailureReason reason) {
		hud->ShowAlert(reason == spades::client::BuildFailureReason::InsufficientBlocks
		                 ? "Insufficient blocks."
		                 : "You cannot place a block there.",
		               Hud::AlertType::Error);
		audio.PlayLocal(SoundId::DryFire);
	}

	void Game::GrenadeExploded(const Grenade &grenade) {
		const Vector3 p = grenade.GetPosition();
		if (p.z > 63.f) {
			effects->Splash(MakeVector3(p.x, p.y, 62.9f));
			audio.Play(SoundId::GrenadeWaterExplode, p, Volume(10.f));
		} else {
			effects->Explosion(p);
			audio.Play(SampleRandomInt(0, 1) ? SoundId::GrenadeExplode1 : SoundId::GrenadeExplode2,
			           p, Volume(30.f, 5.f));
			audio.Play(SoundId::GrenadeExplodeFar, p, Volume(6.f, 40.f));
			audio.Play(SoundId::GrenadeDebris, p, Volume(5.f, 3.f));

			const Handle<GameMap> &map = world->GetMap();
			const IntVector3 center = p.Floor();
			std::vector<IntVector3> cells;
			for (int x = -1; x <= 1; x++)
				for (int y = -1; y <= 1; y++)
					for (int z = -1; z <= 1; z++) {
						const IntVector3 c =
						  IntVector3::Make(center.x + x, center.y + y, center.z + z);
						cells.push_back(c);
						if (c.z >= 0 && c.z <= 61 && map->IsSolidWrapped(c.x, c.y, c.z) &&
						    SampleRandomInt(0, 2) == 0)
							effects->BlockDestroyFragments(c, GetBlockColor(c));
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

#pragma mark - Sounds and effects

	void Game::PlayRandom(SoundId first, int count, Vector3 position, SoundParam param) {
		audio.Play(static_cast<SoundId>(static_cast<int>(first) + SampleRandomInt(0, count - 1)),
		           position, param);
	}

	void Game::PlayerMadeFootstep(Player &p) {
		if (p.GetWade()) {
			PlayRandom(SoundId::Wade1, 4, p.GetOrigin());
			return;
		}
		PlayRandom(SoundId::Footstep1, 8, p.GetOrigin());
		const float sprint = viewWeapon->GetSprintState();
		if (sprint > 0.5f)
			PlayRandom(SoundId::Run1, 12, p.GetOrigin(), Volume(sprint));
	}

	void Game::PlayerJumped(Player &p) {
		audio.Play(p.GetWade() ? SoundId::WaterJump : SoundId::Jump, p.GetOrigin());
	}

	void Game::PlayerLanded(Player &p, bool hurt) {
		audio.Play(hurt          ? SoundId::FallHurt
		           : p.GetWade() ? SoundId::WaterLand
		                         : SoundId::Land,
		           p.GetOrigin());
		if (hurt) {
			const float excess = fallSpeed - FALL_DAMAGE_VELOCITY;
			fallDamage = static_cast<int>(excess * excess * FALL_DAMAGE_SCALAR);
		}
	}

	void Game::PlayerFiredWeapon(Player &player) {
		fireVibration = 1.f;
		muzzleFlash = 0.05f;
		// a shot sounds different under a roof
		const Vector3 eye = player.GetEye();
		bool outdoors = true;
		const Handle<GameMap> &map = world->GetMap();
		for (int z = static_cast<int>(eye.z) - 1; z >= 0 && outdoors; z--)
			outdoors = !map->IsSolidWrapped((int)eye.x, (int)eye.y, z);
		viewWeapon->WeaponFired(player, outdoors);
	}

	void Game::PlayerDryFiredWeapon(Player &) { audio.PlayLocal(SoundId::DryFire, .4f); }
	void Game::PlayerReloadingWeapon(Player &p) { viewWeapon->ReloadingWeapon(p); }

	void Game::PlayerReloadedWeapon(Player &player) {
		viewWeapon->ReloadedWeapon(player);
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

	void Game::PlayerThrewGrenade(Player &, stmp::optional<const Grenade &>) {
		audio.PlayLocal(SoundId::GrenadeThrow, .4f);
	}
	void Game::PlayerMissedSpade(Player &) { audio.PlayLocal(SoundId::SpadeMiss, .2f); }

	void Game::PlayerHitBlockWithSpade(Player &, Vector3 hitPos, IntVector3 block,
	                                   IntVector3 normal) {
		effects->BlockFragments(hitPos + MakeVector3(normal) * .05f, GetBlockColor(block));
		fireVibration = 1.f;
		viewWeapon->HitWithSpade();
		audio.PlayLocal(SoundId::SpadeHitBlock, .1f);
	}

	void Game::PlayerRestocked(Player &) { audio.PlayLocal(SoundId::RestockLocal, .4f); }

	void Game::BulletHitBlock(Vector3 hitPos, IntVector3 block, IntVector3 normal) {
		const Vector3 position = hitPos + MakeVector3(normal) * .05f;
		if (block.z == 63) {
			effects->Splash(position);
			PlayRandom(SoundId::ImpactWater1, 4, position, Volume(2.f));
		} else {
			effects->BlockFragments(position, GetBlockColor(block));
			audio.Play(SoundId::ImpactBlock, position, Volume(2.f));
			PlayRandom(SoundId::Ricochet1, 4, position, Volume(2.f));
		}
	}

	void Game::GrenadeBounced(const Grenade &g) {
		if (g.GetPosition().z < 63.f)
			audio.Play(SoundId::GrenadeBounce, g.GetPosition());
	}
	void Game::GrenadeDroppedIntoWater(const Grenade &g) {
		audio.Play(SoundId::GrenadeDropWater, g.GetPosition());
	}
	void Game::LocalPlayerPulledGrenadePin() { audio.PlayLocal(SoundId::GrenadeFire, .4f); }

	void Game::BlocksFell(std::vector<IntVector3> blocks) {
		if (blocks.empty())
			return;
		effects->Fall(blocks);
		audio.Play(SoundId::BlockFall, MakeVector3(blocks[0]) + .5f);
	}

	void Game::LocalPlayerHurt(HurtType, bool sourceGiven, Vector3 source) {
		hud->AddHurt(sourceGiven ? source - GetPlayer().GetEye() : MakeVector3(0, 0, 0));
	}

#pragma mark - Drawing

	Camera Game::GetCamera() {
		Player &player = GetPlayer();
		const float twoPi = static_cast<float>(M_PI) * 2.f;
		float shownYaw = yaw, shownPitch = pitch, zoom = viewWeapon->GetZoom(player);

		float vibration = fireVibration * fireVibration;
		if (player.GetTool() == Player::ToolSpade)
			vibration *= 0.4f;
		zoom *= 1.f + SampleRandomFloat() * 0.04f * vibration;
		shownPitch += vibration * (1.f - vibration) * 0.01f;
		shownYaw += sinf(vibration * twoPi) * 0.001f;

		// sprint bob
		const float sprint = spades::SmoothStep(viewWeapon->GetSprintState());
		const float step = player.GetWalkAnimationProgress() * twoPi;
		shownYaw += sinf(step) * 0.01f * sprint;
		const float bob = cosf(step);
		shownPitch -= bob * bob * 0.01f * sprint;

		// explosions
		const float blast = std::min(effects->GetVibration() * 10.f, 1.f);
		shownYaw += (SampleRandomFloat() - SampleRandomFloat()) * 0.03f * blast;
		shownPitch += (SampleRandomFloat() - SampleRandomFloat()) * 0.03f * blast;
		shownPitch = std::max(-1.55f, std::min(shownPitch, 1.55f));

		return Camera::Look(player.GetEye(),
		                    MakeVector3(cosf(shownYaw) * cosf(shownPitch),
		                                sinf(shownYaw) * cosf(shownPitch), sinf(shownPitch)),
		                    zoom);
	}

	void Game::AddBlockCursor(ModelRenderer &renderer) {
		Player &player = GetPlayer();
		if (player.GetTool() != Player::ToolBlock || !player.IsAlive() ||
		    !player.IsReadyToUseTool())
			return;

		std::vector<IntVector3> blocks;
		if (player.IsBlockCursorDragging())
			blocks = world->CubeLine(player.GetBlockCursorDragPos(), player.GetBlockCursorPos(), 256);
		else
			blocks.push_back(player.GetBlockCursorPos());

		const bool active = player.IsBlockCursorActive() && CanUseToolNow();
		const uint32_t color = static_cast<int>(blocks.size()) > player.GetNumBlocks()
		                         ? RGBA(255, 0, 0)
		                       : active ? RGBA(255, 255, 255, 0x70)
		                                : RGBA(255, 255, 0, 0x40);
		for (std::size_t n = 0; n < blocks.size() && n < 64; n++) {
			const Vector3 base = MakeVector3(blocks[n]);
			auto corner = [&](int i) {
				return base + MakeVector3((i & 1) ? .99f : .01f, (i & 2) ? .99f : .01f,
				                          (i & 4) ? .99f : .01f);
			};
			for (int i = 0; i < 8; i++)
				for (int axis = 1; axis < 8; axis <<= 1)
					if (!(i & axis))
						renderer.AddLine(corner(i), corner(i | axis), 2.f, color);
		}
	}

	void Game::AddGrenades(ModelRenderer &renderer, const Camera &cam) {
		const Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);
		for (const auto &g : world->GetAllGrenades()) {
			const Vector3 position = g->GetPosition();
			if (position.z > 63.f || cam.ToView(position).z < 0.f ||
			    !effects->IsVisible(eye, position))
				continue;
			renderer.Add(*grenadeModel, Matrix4::Translate(position) *
			                              g->GetOrientation().ToRotationMatrix() *
			                              Matrix4::Scale(0.03f));
		}
	}

	void Game::DrawMuzzleFlash(Gfx &gfx, const Camera &cam) {
		if (muzzleFlash <= 0.f || GetPlayer().GetTool() != Player::ToolWeapon)
			return;
		const Vector3 v = cam.ToView(viewWeapon->GetMuzzlePosition());
		if (v.z < 0.1f)
			return;
		float x, y;
		cam.ViewToScreen(v, x, y);
		const float half = (.07f + SampleRandomFloat() * .03f) / v.z * (ViewH * 0.5f) / cam.tanY;
		const float xy[8] = {x - half, y - half, x + half, y - half,
		                     x - half, y + half, x + half, y + half};
		gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h,
		              RGBA(128, 96, 48, 0x80), true);
	}

	void Game::Render(Gfx &gfx, int detail) {
		Player &player = GetPlayer();
		const Camera cam = GetCamera();

		worldView->Render(*world->GetMap(), *surface, cam, world->GetFogColor(), detail);
		worldView->Draw(gfx);

		ModelRenderer renderer(cam);
		effects->DrawSolid(renderer, cam);
		AddGrenades(renderer, cam);
		AddBlockCursor(renderer);
		renderer.Flush(gfx);
		effects->DrawSmoke(gfx, cam);

		if (player.IsAlive()) {
			gfx.ClearDepth();
			viewWeapon->Draw(renderer, player, world->GetTime());
			DrawMuzzleFlash(gfx, cam);
			renderer.Flush(gfx);
		}

		hudState.detail = detail;
		hudState.aimDownState = viewWeapon->GetAimDownState();
		hud->Draw(gfx, *world, player, hudState);
	}
} // namespace ps2
