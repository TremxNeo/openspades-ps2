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
#include <Client/Grenade.h>
#include <Client/Player.h>
#include <Client/Weapon.h>

#include "button_icons.h"
#include "language.h"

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
		constexpr float Pi = static_cast<float>(M_PI);
		constexpr float MaxPitch = 1.5f; // about 86 degrees
		constexpr const char *NightNotice = "It is night. Flashlight: " ICON_DPAD_RIGHT;

		SoundParam Volume(float volume, float referenceDistance = 1.f) {
			SoundParam param;
			param.volume = volume;
			param.referenceDistance = referenceDistance;
			return param;
		}

		/** Where somebody looks who has turned by `yaw` and `pitch`. */
		Vector3 Direction(float yaw, float pitch) {
			return MakeVector3(cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch));
		}
	} // namespace

	Game::Game(Menu::Context context, Settings &settings, const Assets &assets, Audio &audio)
	    : settings(settings), audio(audio), viewWeapon(new ViewWeapon(assets, audio)),
	      bodies(assets), freePosition(MakeVector3(256, 256, 4)),
	      freeVelocity(MakeVector3(0, 0, 0)), menu(context), controls(settings),
	      grenadeModel(assets.GetModel(ModelId::Grenade)), heldLight(MakeVector3(1, 1, 1)),
	      flashlightFront(MakeVector3(1, 0, 0)) {}

	Game::~Game() {
		redraw = nullptr;
		ReplaceWorld(nullptr);
	}

	void Game::ReplaceWorld(std::unique_ptr<World> newWorld) {
		if (IsReady() && redraw) {
			// the last pictures of it may still be on their way to the TV
			hidden = true;
			for (int i = 0; i < 3; i++)
				redraw();
			hidden = false;
		}
		if (world)
			world->SetListener(nullptr);
		// all of these look at the old map
		audio.SetMap(nullptr);
		mapScreen.SetOpen(false);
		hud.reset();
		effects.reset();
		worldView.reset();
		surface.reset();
		flashlights.Clear();
		flashes.Clear();
		corpses.Clear();
		world = std::move(newWorld);
		watched = -1;
	}

	void Game::PrepareWorld() {
		const Handle<GameMap> &map = world->GetMap();
		surface.reset(new SurfaceMap(*map, world->GetFogColor()));
		surface->SetLight(GetSunlight());
		surface->SetLamps(&flashes, &flashlights);
		worldView.reset(new WorldView(*map, *surface));
		numMade = 0;
		effects.reset(new Effects(*map, *surface));
		mapTracers.Clear();
		hud.reset(new Hud(*surface));
		shownDistance = 0;
		world->SetListener(this);
	}

	void Game::PlayerAppeared() {
		Player &player = GetPlayer();
		const Vector3 front = player.GetFront();
		yaw = atan2f(front.y, front.x);
		pitch = asinf(std::max(-1.f, std::min(front.z, 1.f)));
		controls.Reset();
		aimAssist.Reset();
		watched = -1;
		wantsReload = false;
		if (player.IsSpectator())
			return;
		SelectColor(paletteIndex);
		viewWeapon->Reset(player);
		flashlightFront = front;
		hud->Clear();
		fireVibration = muzzleFlash = deadTime = 0.f;
	}

#pragma mark - Controls

	void Game::SwitchFlashlight(bool on, bool audible) {
		if (on == flashlight)
			return;
		flashlight = on;
		flashlightTime = 0.f;
		if (on && hud)
			hud->HideAlert(Tr(NightNotice));
		if (audible)
			audio.PlayMessage(SoundId::Flashlight);
	}

	void Game::SelectColor(int index) {
		paletteIndex = index & 63;
		hudState.paletteIndex = paletteIndex;
		GetPlayer().SetHeldBlockColor(Hud::PaletteColor(paletteIndex));
		ColorSelected();
	}

	void Game::SelectTool(Player::ToolType tool) {
		Player &player = GetPlayer();
		if (tool == player.GetTool() || !player.IsToolSelectable(tool))
			return;
		player.SetTool(tool);
		ToolSelected();
	}

	void Game::SelectNextTool(int step) {
		Player &player = GetPlayer();
		int tool = player.GetTool();
		for (int i = 0; i < 4; i++) {
			tool = (tool + step) & 3;
			if (player.IsToolSelectable(static_cast<Player::ToolType>(tool)))
				break;
		}
		SelectTool(static_cast<Player::ToolType>(tool));
	}

	void Game::ChooseColor(float dt, const PadState &pad, uint32_t pressed) {
		if (pressed & ButtonDown)
			SelectColor(paletteIndex + 1);
		// one step at a time, and again while the stick stays there
		constexpr float Threshold = 0.5f, FirstDelay = 0.3f, Delay = 0.12f;
		const float x = fabsf(pad.rx), y = fabsf(pad.ry);
		if (std::max(x, y) < Threshold) {
			colorRepeat = -1.f;
			return;
		}
		const bool first = colorRepeat < 0.f;
		colorRepeat = std::max(colorRepeat - dt, 0.f);
		if (!first && colorRepeat > 0.f)
			return;
		colorRepeat = first ? FirstDelay : Delay;
		// 8 hues below each other, with 8 shades each
		int column = paletteIndex & 7, row = paletteIndex >> 3;
		if (x > y)
			column += pad.rx > 0.f ? 1 : -1;
		else
			row += pad.ry > 0.f ? 1 : -1;
		SelectColor(((row & 7) << 3) | (column & 7));
	}

	void Game::CopyColor() {
		Player &player = GetPlayer();
		const World::WeaponRayCastResult seen =
		  world->WeaponRayCast(player.GetEye(), player.GetFront(), player.GetId());
		IntVector3 color = world->GetFogColor();
		if (seen.hit && seen.playerId) {
			Player &other = world->GetPlayer(*seen.playerId).value();
			color = other.GetTool() == Player::ToolBlock ? other.GetBlockColor() : other.GetColor();
		} else if (seen.hit) {
			const uint32_t c = world->GetMap()->GetColorWrapped(seen.blockPos.x, seen.blockPos.y,
			                                                    seen.blockPos.z);
			color = IntVector3::Make(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff);
		}
		player.SetHeldBlockColor(color);
		hudState.paletteIndex = -1;
		ColorSelected();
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

		hudState.choosingColor =
		  player.GetTool() == Player::ToolBlock && (held & ButtonDown) != 0;
		PadState look = pad;
		if (hudState.choosingColor) {
			ChooseColor(dt, pad, pressed);
			look.rx = look.ry = 0.f;
		}
		const float zoom = viewWeapon->GetZoom(player);
		AimAssist::Help assist;
		if (settings.assist && player.GetTool() == Player::ToolWeapon)
			assist = aimAssist.Update(dt, *world, player, player.GetFront(), zoom, atmosphere,
			                          settings.assist);
		else
			aimAssist.Reset();
		const Controls::Turn turn = controls.Look(look, zoom, assist, dt);
		yaw += turn.yaw;
		pitch = std::max(-MaxPitch, std::min(pitch + turn.pitch, MaxPitch));
		player.SetOrientation(Direction(yaw, pitch));

		if (pressed & ButtonLeft)
			settings.ChangeSmallMap(1);
		if (pressed & ButtonRight)
			FlashlightPressed();
		// Servers cannot see keys, but they are told of the colour. So "Press [E] to open"
		// waits for this, whatever one holds.
		if ((pressed & ButtonDown) && player.GetTool() != Player::ToolBlock)
			CopyColor();

		if (pressed & ButtonR1)
			SelectNextTool(1);
		if (pressed & ButtonL1)
			SelectNextTool(3);
		if (pressed & ButtonTriangle)
			SelectTool(player.GetTool() == Player::ToolSpade ? Player::ToolBlock
			                                                 : Player::ToolSpade);
		Weapon &gun = player.GetWeapon();
		if (pressed & ButtonSquare) {
			if (player.GetTool() == Player::ToolWeapon) {
				wantsReload = true;
			} else if (player.GetTool() == Player::ToolBlock) {
				CopyColor();
			}
		}

		const PlayerInput input = controls.Move(pad, pressed, keyHeld, player, dt);

		// L2 is for placing blocks; that leaves R2 for a whole line of them
		const bool swapped = player.GetTool() == Player::ToolBlock;
		WeaponInput weapon;
		weapon.primary = (held & (swapped ? ButtonL2 : ButtonR2)) != 0;
		weapon.secondary = (held & (swapped ? ButtonR2 : ButtonL2)) != 0;
		if (!CanUseToolNow())
			weapon = WeaponInput();
		if (player.GetTool() == Player::ToolWeapon) {
			// all but the shotgun have to finish reloading first
			if (player.IsAwaitingReloadCompletion() && !gun.IsReloadSlow())
				weapon = WeaponInput();
			if (gun.GetAmmo() == 0) {
				if (weapon.primary && (pressed & ButtonR2)) {
					PlayerDryFiredWeapon(player);
					wantsReload = true;
				}
				weapon.primary = false;
			}
		}
		wantsReload = wantsReload && player.GetTool() == Player::ToolWeapon &&
		              gun.GetAmmo() < gun.GetClipSize() && gun.GetStock() > 0 &&
		              !gun.IsReloading() && !player.IsAwaitingReloadCompletion();
		// a server might cancel a reload if aiming ends after it
		if (wantsReload)
			weapon = WeaponInput();

		player.SetInput(input);
		player.SetWeaponInput(weapon);
		InputChanged();
		if (wantsReload) {
			player.Reload();
			ReloadStarted();
			wantsReload = false;
		}

		// is the selected tool no longer usable (out of grenades)?
		if (!player.IsToolSelectable(player.GetTool())) {
			player.SetWeaponInput(WeaponInput());
			InputChanged();
			SelectNextTool(3);
		}

		// say how long the line of blocks is going to be
		if (player.GetTool() == Player::ToolBlock && player.GetWeaponInput().secondary &&
		    player.IsBlockCursorDragging()) {
			if (player.IsBlockCursorActive()) {
				const int n = static_cast<int>(
				  world->CubeLine(player.GetBlockCursorDragPos(), player.GetBlockCursorPos(), 256)
				    .size());
				hud->ShowAlert(Say(n == 1 ? "{0} block" : "{0} blocks", std::to_string(n)),
				               n > player.GetNumBlocks() ? Hud::AlertType::Warning
				                                         : Hud::AlertType::Notice,
				               0.f);
			} else {
				hud->ShowAlert(Say("{0} blocks", "--"), Hud::AlertType::Warning, 0.f);
			}
		}
	}

	Player *Game::GetWatchedPlayer() {
		if (IsAlive())
			return GetLocalPlayer();
		if (watched >= 0) {
			auto p = world->GetPlayer(static_cast<unsigned int>(watched));
			if (p && !p->IsSpectator())
				return &*p;
			watched = -1;
		}
		return IsPlaying() ? GetLocalPlayer() : nullptr;
	}

	void Game::WatchNext(int step) {
		const int n = static_cast<int>(world->GetNumPlayerSlots());
		Player *const local = GetLocalPlayer();
		int i = watched < 0 ? (step > 0 ? -1 : n) : watched;
		for (int count = 0; count < n; count++) {
			i = (i + step + n) % n;
			auto p = world->GetPlayer(static_cast<unsigned int>(i));
			// players may only watch their own team
			if (p && !p->IsSpectator() && p->IsAlive() && &*p != local &&
			    (!IsPlaying() || p->GetTeamId() == local->GetTeamId())) {
				watched = i;
				return;
			}
		}
		watched = -1;
	}

	/** As in `Client::UpdateLocalSpectator`, but it goes through walls. */
	void Game::MoveCamera(float dt, const PadState &pad) {
		const Controls::Turn turn = controls.Look(pad, 1.f, AimAssist::Help(), dt);
		yaw += turn.yaw;
		pitch = std::max(-MaxPitch, std::min(pitch + turn.pitch, MaxPitch));
		if (GetWatchedPlayer())
			return;

		freeVelocity *= powf(.3f, dt);
		const Vector3 front = Direction(yaw, pitch), up = MakeVector3(0, 0, -1),
		              right = MakeVector3(-sinf(yaw), cosf(yaw), 0.f);
		const float speed = ((pad.buttons & (ButtonL3 | ButtonR2)) ? 60.f : 20.f) * dt;
		const float dead = 0.2f;
		if (fabsf(pad.ly) > dead)
			freeVelocity -= front * (pad.ly * speed);
		if (fabsf(pad.lx) > dead)
			freeVelocity += right * (pad.lx * speed);
		if (pad.buttons & ButtonCross)
			freeVelocity += up * speed;
		if (pad.buttons & ButtonCircle)
			freeVelocity -= up * speed;
		freePosition += freeVelocity * dt;
		freePosition.x = std::max(0.f, std::min(freePosition.x, 511.9f));
		freePosition.y = std::max(0.f, std::min(freePosition.y, 511.9f));
		freePosition.z = std::max(-20.f, std::min(freePosition.z, 62.f));
	}

	void Game::HandleSelect(const PadState &pad, uint32_t &pressed) {
		if (pressed & ButtonSelect)
			selectHeld = true;
		keyHeld = keyHeld && (pad.buttons & ButtonR1);
		if ((pad.buttons & ButtonSelect) && (pressed & ButtonSquare)) {
			pressed &= ~ButtonSquare;
			selectHeld = false;
			hudState.hidden = !hudState.hidden;
			hudState.hiddenTime = 0.f;
		} else if ((pad.buttons & ButtonSelect) && (pressed & ButtonR1)) {
			pressed &= ~ButtonR1;
			selectHeld = false;
			keyHeld = true;
		} else if (selectHeld && !(pad.buttons & ButtonSelect)) {
			selectHeld = false;
			SelectPressed();
		}
	}

	void Game::Update(float dt, const PadState &pad) {
		uint32_t pressed = pad.buttons & ~previousButtons;
		previousButtons = pad.buttons;
		const MenuInput::Buttons buttons = menuInput.Update(dt, pad);
		hudState.padConnected = pad.connected;
		if (!IsReady()) {
			UpdateWithoutWorld(dt, buttons);
			return;
		}

		// The world goes on behind these screens. The button that closes one is not
		// for the player either.
		bool busy = menu.IsOpen() || mapScreen.IsOpen();
		if (UpdateScreens(dt, buttons)) {
			busy = true;
			hudState.showHelp = false;
			mapScreen.SetOpen(false);
			menu.SetOpen(false);
		} else {
			if ((pressed & ButtonSelect) && hudState.showHelp)
				hudState.showHelp = false;
			else if (!busy)
				HandleSelect(pad, pressed);
			else
				selectHeld = keyHeld = false;
			const Menu::Action action = menu.Update(dt, buttons, settings);
			if (action != Menu::Action::None)
				HandleMenu(action);
			if (menu.IsOpen()) {
				hudState.showHelp = false;
				mapScreen.SetOpen(false);
			} else if (mapScreen.IsOpen()) {
				if (pressed & (ButtonLeft | ButtonRight))
					settings.ChangeSmallMap((pressed & ButtonRight) ? 1 : -1);
				if (pressed & (ButtonUp | ButtonCircle))
					mapScreen.SetOpen(false);
			} else if (!busy && (pressed & ButtonUp)) {
				mapScreen.SetOpen(true);
			}
			busy = busy || menu.IsOpen() || mapScreen.IsOpen();
		}

		PadState given = busy ? PadState() : pad;
		uint32_t givenPressed = busy ? 0 : pressed;
		TakeInput(dt, given, givenPressed, busy);
		if (IsAlive()) {
			HandleInput(dt, given, givenPressed);
		} else {
			MoveCamera(dt, given);
			deadTime += dt;
			if (!busy)
				HandleWaiting(givenPressed);
		}

		Vector3 front = MakeVector3(1, 0, 0);
		if (IsAlive())
			front = GetPlayer().GetFront();
		StepWorld(dt);
		// a server can end a match, too
		if (!IsReady())
			return;
		if (IsAlive()) {
			// recoil turns the player
			const Vector3 newFront = GetPlayer().GetFront();
			if (newFront.x != front.x || newFront.y != front.y || newFront.z != front.z) {
				yaw = atan2f(newFront.y, newFront.x);
				pitch = asinf(std::max(-1.f, std::min(newFront.z, 1.f)));
				pitch = std::max(-MaxPitch, std::min(pitch, MaxPitch));
			}
		}

		bodies.Update(dt, *world);
		corpses.Update(dt, *world->GetMap(), WaterWaves(world->GetTime(), settings.waves),
		               MakeVector3(shownFrom.x, shownFrom.y, shownFrom.z));
		effects->Update(dt);
		mapTracers.Update(dt);
		for (const Effects::Noise &noise : effects->GetNoises())
			audio.Play(noise.sound, noise.place, noise.param);
		flashlights.Update(dt);
		flashes.Update(dt);
		clouds.Update(dt);
		surface->Update();
		hud->Update(dt, settings.smallMap);
		hudState.hiddenTime += dt;
		fogWait = std::max(fogWait - dt, 0.f);
		fireVibration = std::max(fireVibration - dt * 10.f, 0.f);
		muzzleFlash = std::max(muzzleFlash - dt, 0.f);
		if (!IsAlive()) {
			const Camera cam = GetCamera();
			const Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);
			if (settings.lensFlare)
				lensFlare.Update(dt, eye, *surface, settings.clouds && clouds.HidesSun(eye));
			audio.SetMap(settings.echo ? world->GetMap().GetPointerOrNull() : nullptr);
			audio.SetListener(eye, MakeVector3(-sinf(yaw), cosf(yaw), 0.f));
			return;
		}

		Player &player = GetPlayer();
		viewWeapon->Update(dt, player);
		if (!knowsNight && IsNight() && !flashlight)
			ShowNotice(Tr(NightNotice), Hud::AlertType::Notice);
		knowsNight = IsNight();
		if (settings.lensFlare)
			lensFlare.Update(dt, player.GetEye(), *surface,
			                 settings.clouds && clouds.HidesSun(player.GetEye()));
		// as in ClientPlayer::Update
		flashlightTime += dt;
		const Vector3 lag = player.GetFront() - flashlightFront;
		if (lag.GetLength() > 0.1f)
			flashlightFront += lag.Normalize() * (lag.GetLength() - 0.1f);
		flashlightFront = (flashlightFront +
		                   (player.GetFront() - flashlightFront) * (1.f - expf(-13.8f * dt)))
		                    .Normalize();
		heldLight += (surface->LightAt(player.GetEye()) - heldLight) * std::min(dt * 8.f, 1.f);
		audio.SetMap(settings.echo ? world->GetMap().GetPointerOrNull() : nullptr);
		audio.SetListener(player.GetEye(), player.GetRight());
	}

#pragma mark - Sounds and effects

	uint32_t Game::GetBlockColor(IntVector3 b) {
		return world->GetMap()->GetColorWrapped(b.x, b.y, b.z) & 0xffffff;
	}

	void Game::Fragments(IntVector3 b, Vector3 towards) {
		if (effects && b.z >= 0 && b.z <= 61 && world->GetMap()->IsSolidWrapped(b.x, b.y, b.z))
			effects->BlockDestroyFragments(b, GetBlockColor(b), towards);
	}

	void Game::BlastFragments(IntVector3 center) {
		// up, and to wherever there is room beside the hole
		const Handle<GameMap> &map = world->GetMap();
		Vector3 towards = MakeVector3(0, 0, -1);
		for (int side : {-2, 2}) {
			if (!map->IsSolidWrapped(center.x + side, center.y, center.z))
				towards.x += side;
			if (!map->IsSolidWrapped(center.x, center.y + side, center.z))
				towards.y += side;
		}
		for (int x = -1; x <= 1; x++)
			for (int y = -1; y <= 1; y++)
				for (int z = -1; z <= 1; z++)
					Fragments(center + IntVector3::Make(x, y, z), towards);
	}

	void Game::PlayRandom(SoundId first, int count, Vector3 position, SoundParam param) {
		audio.Play(static_cast<SoundId>(static_cast<int>(first) + SampleRandomInt(0, count - 1)),
		           position, param);
	}

	void Game::PlayTool(Player &p, SoundId id, float x, float volume) {
		if (IsLocal(p))
			audio.PlayLocal(id, x, Volume(volume));
		else
			audio.Play(id, p.GetEye() + p.GetFront() * 0.5f + p.GetRight() * 0.3f, Volume(volume));
	}

	bool Game::IsUnderRoof(Vector3 position) {
		const Handle<GameMap> &map = world->GetMap();
		for (int z = static_cast<int>(position.z) - 1; z >= 0; z--)
			if (map->IsSolidWrapped((int)position.x, (int)position.y, z))
				return true;
		return false;
	}

	void Game::PlayerMadeFootstep(Player &p) {
		if (p.GetWade()) {
			PlayRandom(SoundId::Wade1, 4, p.GetOrigin());
			effects->Ripple(OnWater(p));
			return;
		}
		PlayRandom(SoundId::Footstep1, 8, p.GetOrigin());
		const float sprint = IsLocal(p) ? viewWeapon->GetSprintState() : bodies.GetSprintState(p);
		if (sprint > 0.5f)
			PlayRandom(SoundId::Run1, 12, p.GetOrigin(), Volume(sprint));
	}

	Vector3 Game::OnWater(Player &p) {
		const Vector3 at = p.GetPosition();
		const WaterWaves waves(world->GetTime(), settings.waves);
		return MakeVector3(at.x, at.y, 62.9f - waves.GetHeight(at.x, at.y));
	}

	void Game::PlayerJumped(Player &p) {
		if (p.GetWade())
			effects->Ripple(OnWater(p));
		audio.Play(p.GetWade() ? SoundId::WaterJump : SoundId::Jump, p.GetOrigin());
	}

	void Game::PlayerLanded(Player &p, bool hurt) {
		if (p.GetWade())
			effects->Splash(OnWater(p), .5f, Effects::AroundPlayer);
		audio.Play(hurt          ? SoundId::FallHurt
		           : p.GetWade() ? SoundId::WaterLand
		                         : SoundId::Land,
		           p.GetOrigin());
	}

	void Game::EjectCasing(Player &p) {
		const bool local = IsLocal(p);
		effects->EjectCasing(local ? viewWeapon->GetEjectPosition() : bodies.GetEjectPosition(p), p,
		                     local);
	}

	void Game::PlayerEjectedShell(Player &p) {
		if (p.IsAlive() && p.IsToolWeapon())
			EjectCasing(p);
	}

	void Game::PlayerFiredWeapon(Player &p) {
		const bool local = IsLocal(p);
		const Vector3 muzzle = local ? viewWeapon->GetMuzzlePosition() : bodies.GetMuzzle(p);
		// `Client::MuzzleFire`
		if ((muzzle - p.GetEye()).GetLength() < 3.f && effects->IsNear(muzzle) &&
		    (local || SampleRandomFloat() <= effects->GetPlenty()))
			flashes.Add(muzzle, 5.f, .8f, .08f);
		// the pump of a shotgun does this later
		if (p.GetWeaponType() != SHOTGUN_WEAPON)
			EjectCasing(p);
		if (local) {
			fireVibration = 1.f;
			muzzleFlash = 0.05f;
			// a shot sounds different under a roof
			viewWeapon->WeaponFired(p, !IsUnderRoof(p.GetEye()));
			return;
		}
		// `ThirdPerson.as` of each gun
		bodies.WeaponFired(p);
		const SoundParam param = Volume(20.f);
		switch (p.GetWeaponType()) {
			case RIFLE_WEAPON: audio.Play(SoundId::RifleFire, muzzle, param); break;
			case SMG_WEAPON: PlayRandom(SoundId::SmgFire1, 4, muzzle, param); break;
			case SHOTGUN_WEAPON: audio.Play(SoundId::ShotgunFire, muzzle, param); break;
		}
	}

	void Game::PlayerDryFiredWeapon(Player &p) { PlayTool(p, SoundId::DryFire, .4f); }

	void Game::PlayerReloadingWeapon(Player &p) {
		if (IsLocal(p)) {
			viewWeapon->ReloadingWeapon(p);
			return;
		}
		PlayTool(p,
		         p.GetWeaponType() == RIFLE_WEAPON ? SoundId::RifleReload
		         : p.GetWeaponType() == SMG_WEAPON ? SoundId::SmgReload
		                                           : SoundId::ShotgunReload,
		         0.f, 0.2f);
	}

	void Game::PlayerReloadedWeapon(Player &p) {
		if (IsLocal(p))
			viewWeapon->ReloadedWeapon(p);
		else if (p.GetWeaponType() == SHOTGUN_WEAPON)
			PlayTool(p, SoundId::ShotgunCock, 0.f, 0.2f);
	}

	void Game::PlayerChangedTool(Player &p) {
		// the local player hears this from `ViewWeapon`
		if (!IsLocal(p))
			PlayTool(p, SoundId::SwitchTool, 0.f);
	}

	void Game::PlayerThrewGrenade(Player &p, stmp::optional<const Grenade &>) {
		PlayTool(p, SoundId::GrenadeThrow, .4f);
	}
	void Game::PlayerMissedSpade(Player &p) { PlayTool(p, SoundId::SpadeMiss, .2f); }

	void Game::PlayerHitBlockWithSpade(Player &p, Vector3 hitPos, IntVector3 block,
	                                   IntVector3 normal) {
		effects->BlockFragments(hitPos + MakeVector3(normal) * .05f, GetBlockColor(block));
		if (IsLocal(p))
			fireVibration = 1.f;
		PlayTool(p, SoundId::SpadeHitBlock, .1f);
	}

	void Game::PlayerRestocked(Player &p) {
		if (IsLocal(p))
			audio.PlayLocal(SoundId::RestockLocal, .4f);
	}

	void Game::PlayerKilledPlayer(Player &killer, Player &victim, KillType type) {
		if (IsLocal(victim)) {
			// now the camera looks down on them
			pitch = Pi / 6.f;
			deadTime = 0.f;
			watched = -1;
			menu.SetOpen(false);
		} else if (type == KillTypeWeapon || type == KillTypeHeadshot) {
			PlayRandom(SoundId::Flesh1, 3, victim.GetEye(), Volume(4.f));
		}
		if (type == KillTypeGrenade || type == KillTypeHeadshot || type == KillTypeMelee ||
		    type == KillTypeWeapon)
			effects->Blood(victim.GetEye());
		AddCorpse(killer, victim, type);
	}

	void Game::AddCorpse(Player &killer, Player &victim, KillType type) {
		if (victim.IsSpectator())
			return;
		Corpse &corpse = corpses.Add(victim);
		if (type == KillTypeGrenade) {
			corpse.AddImpulse(MakeVector3(0, 0, -4.f - SampleRandomFloat() * 4.f));
		} else if (&killer != &victim) {
			const float speed = type == KillTypeMelee                      ? 6.f
			                    : killer.GetWeaponType() == SMG_WEAPON     ? 2.8f
			                    : killer.GetWeaponType() == SHOTGUN_WEAPON ? 4.5f
			                                                               : 3.5f;
			const Vector3 push = (victim.GetPosition() - killer.GetPosition()).Normalize() * speed;
			if (type == KillTypeHeadshot)
				corpse.AddHeadImpulse(push * 4.f, 1.f);
			else if (type == KillTypeMelee)
				corpse.AddHeadImpulse(push * 4.f, .35f);
			corpse.AddImpulse(push);
		}
		corpse.AddImpulse(victim.GetVelocity() * 32.f);
	}

	void Game::AddBulletTracer(Player &p, Vector3, Vector3 end) {
		float speed = p.GetWeaponType() == RIFLE_WEAPON ? 700.f
		              : p.GetWeaponType() == SMG_WEAPON ? 360.f
		                                                : 500.f;
		// one's own would look slow
		if (IsLocal(p))
			speed *= 2.f;
		const Vector3 muzzle = IsLocal(p) ? viewWeapon->GetMuzzlePosition() : bodies.GetMuzzle(p);
		effects->Tracer(muzzle, end, speed);
		mapTracers.Add(muzzle, end, speed);
	}

	void Game::BulletHitBlock(Vector3 hitPos, IntVector3 block, IntVector3 normal) {
		const Vector3 position = hitPos + MakeVector3(normal) * .05f;
		if (block.z == 63) {
			effects->Splash(position, .6f);
			PlayRandom(SoundId::ImpactWater1, 4, position, Volume(2.f));
		} else {
			effects->BlockFragments(position, GetBlockColor(block));
			effects->Sparks(position, MakeVector3(normal));
			audio.Play(SoundId::ImpactBlock, position, Volume(2.f));
			PlayRandom(SoundId::Ricochet1, 4, position, Volume(2.f));
		}
	}
	void Game::GrenadeExploded(const Grenade &grenade) {
		const Vector3 p = grenade.GetPosition();
		if (p.z > 63.f) {
			effects->Splash(MakeVector3(p.x, p.y, 62.9f), 3.f);
			audio.Play(SoundId::GrenadeWaterExplode, p, Volume(10.f));
			return;
		}
		effects->Explosion(p);
		if (effects->IsNear(p))
			flashes.Add(p, 10.f, 2.f, .4f);
		corpses.Blast(p);
		audio.Play(SampleRandomInt(0, 1) ? SoundId::GrenadeExplode1 : SoundId::GrenadeExplode2, p,
		           Volume(30.f, 5.f));
		audio.Play(SoundId::GrenadeExplodeFar, p, Volume(6.f, 40.f));
		audio.Play(SoundId::GrenadeDebris, p, Volume(5.f, 3.f));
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

	void Game::LocalPlayerBuildError(spades::client::BuildFailureReason reason) {
		hud->ShowAlert(reason == spades::client::BuildFailureReason::InsufficientBlocks
		                 ? Tr("Insufficient blocks.")
		                 : Tr("You cannot place a block there."),
		               Hud::AlertType::Error);
		audio.PlayLocal(SoundId::DryFire);
	}

#pragma mark - Drawing

	Camera Game::LookFrom(Vector3 position, float yaw, float pitch, float zoom) const {
		return Camera::Look(
		  position, Direction(yaw, std::max(-1.55f, std::min(pitch, 1.55f))),
		  tanf(Settings::Fields[settings.field] * (Pi / 360.f)) / zoom,
		  settings.IsWide() ? 16.f / 9.f : 4.f / 3.f);
	}

	Camera Game::GetCamera() {
		Player *const shown = GetWatchedPlayer();
		const float blast = std::min(effects->GetVibration() * 10.f, 1.f);
		if (!shown)
			return LookFrom(freePosition, yaw, pitch, 1.f);
		if (!IsAlive()) {
			// around somebody else, or the player's own body
			Vector3 center = shown->GetEye();
			const Corpse *const corpse = shown->IsAlive() ? nullptr : corpses.Find(shown->GetId());
			if (corpse)
				center = corpse->GetCenter() - MakeVector3(0, 0, 0.7f);
			const Vector3 back = Direction(yaw, pitch) * -1.f;
			float distance = 5.f;
			if (IsLocal(*shown))
				distance -= 3.f * expf(-deadTime);
			auto wall = world->GetMap()->CastRay2(center, back, 16);
			if (wall.hit && !wall.startSolid)
				distance =
				  std::max(std::min(distance, (wall.hitPos - center).GetLength() - 0.3f), 0.1f);
			return LookFrom(center + back * distance, yaw, pitch, 1.f);
		}

		Player &player = *shown;
		float shownYaw = yaw, shownPitch = pitch, zoom = viewWeapon->GetZoom(player);

		float vibration = fireVibration * fireVibration;
		if (player.GetTool() == Player::ToolSpade)
			vibration *= 0.4f;
		zoom *= 1.f + SampleRandomFloat() * 0.04f * vibration;
		shownPitch += vibration * (1.f - vibration) * 0.01f;
		shownYaw += sinf(vibration * Pi * 2.f) * 0.001f;

		// sprint bob
		const float sprint = spades::SmoothStep(viewWeapon->GetSprintState());
		const float step = player.GetWalkAnimationProgress() * Pi * 2.f;
		shownYaw += sinf(step) * 0.01f * sprint;
		const float bob = cosf(step);
		shownPitch -= bob * bob * 0.01f * sprint;

		// explosions
		shownYaw += (SampleRandomFloat() - SampleRandomFloat()) * 0.03f * blast;
		shownPitch += (SampleRandomFloat() - SampleRandomFloat()) * 0.03f * blast;
		return LookFrom(player.GetEye(), shownYaw, shownPitch, zoom);
	}

	void Game::AddBlockCursor(ModelRenderer &renderer) {
		Player &player = GetPlayer();
		if (player.GetTool() != Player::ToolBlock || !player.IsReadyToUseTool())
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
		for (const auto &g : world->GetAllGrenades()) {
			const Vector3 position = g->GetPosition();
			if (position.z > 63.f || cam.ToView(position).z < 0.f)
				continue;
			renderer.LightLike(*surface, position);
			renderer.Add(grenadeModel, Matrix4::Translate(position) *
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
		const float size = (.07f + SampleRandomFloat() * .03f) / v.z;
		const float w = size * (ViewW * 0.5f) / cam.tanX, h = size * (ViewH * 0.5f) / cam.tanY;
		const float xy[8] = {x - w, y - h, x + w, y - h, x - w, y + h, x + w, y + h};
		gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h,
		              RGBA(128, 96, 48, 0x80), true);
	}
	bool Game::GetSpot(const Camera &cam, Gfx::Spot &spot) {
		const Vector3 v = cam.ToView(MakeVector3(cam.x, cam.y, cam.z) + flashlightFront);
		if (v.z < 0.2f)
			return false;
		cam.ViewToScreen(v, spot.x, spot.y);
		// usually, it shines 45 degrees to each side
		const Flashlights::Beam &beam = flashlights.GetBeam(GetPlayer().GetId());
		const Flashlights::Beam usual;
		const float edge = std::min(tanf(beam.cone * (3.14159265f / 512.f)), 4.f);
		spot.radiusX = ViewW * 0.5f / cam.tanX * edge;
		spot.radiusY = ViewH * 0.5f / cam.tanY * edge;
		// By day, it is not as strong as on the desktop, where the sun makes up for that.
		spot.strength = (IsNight() ? 1.5f : 1.f) * (1.f - expf(flashlightTime * -5.f));
		spot.color = Gfx::SpotlightColor();
		spot.color.x *= static_cast<float>(beam.color[0]) / usual.color[0];
		spot.color.y *= static_cast<float>(beam.color[1]) / usual.color[1];
		spot.color.z *= static_cast<float>(beam.color[2]) / usual.color[2];
		return true;
	}

	void Game::PrepareAtmosphere(const Camera &cam) {
		const IntVector3 fogColor = IsNight() ? IntVector3::Make(0, 0, 0) : world->GetFogColor();
		// There is less in a view through the sights, and one looks at what is far away.
		const int distance = std::max(GetDistance(), zoomed ? LeastZoomed : 0);
		Atmosphere::Style wanted;
		wanted.sunlight = settings.sunlight;
		wanted.fog = settings.naturalFog;
		wanted.water = settings.waves;
		wanted.night = IsNight();
		if (IsAlive())
			wanted.lightReach = flashlights.GetBeam(GetPlayer().GetId()).reach;
		// a server can change the colour all the time
		const bool newFog = !(fogColor == shownFog) && fogWait <= 0.f;
		if (!(wanted == style) || distance != shownDistance || newFog) {
			surface->SetLight(GetSunlight());
			atmosphere.Set(wanted, fogColor, distance);
			worldView->SetAtmosphere(atmosphere);
			style = wanted;
			shownDistance = distance;
			shownFog = fogColor;
			fogWait = 0.25f;
		}
		atmosphere.SetWater(style, distance, 63.f - cam.z);
	}

	void Game::Render(Gfx &gfx) {
		if (!IsReady() || hidden || HasToWait()) {
			DrawWithoutWorld(gfx);
			return;
		}
		Player *const local = IsAlive() ? GetLocalPlayer() : nullptr;
		if (mapScreen.IsOpen()) {
			mapScreen.Draw(gfx, *surface, *world, GetViewpoint(), settings);
			DrawScreens(gfx);
			return;
		}
		mapScreen.Rest();

		const Camera cam = shownFrom = GetCamera();
		zoomed = local && viewWeapon->GetAimDownState() > 0.5f;
		PrepareAtmosphere(cam);
		worldView->SetGrass(settings.grass, effects->GetPlenty(), world->GetTime());
		worldView->Prepare(cam, shownDistance, style.water ? world->GetTime() : -1.f);

		const bool night = style.night;
		Gfx::Spot spot;
		const bool hasSpot = flashlight && local && !flashlights.IsDark(local->GetId()) &&
		                     GetSpot(cam, spot);
		if (!local)
			flashlights.SwitchOffOwn();
		else
			flashlights.SetOwn(flashlights.GetBeam(local->GetId()), MakeVector3(cam.x, cam.y, cam.z),
			                   flashlightFront, hasSpot ? spot.strength : 0.f);

		ModelRenderer renderer(cam, atmosphere, gfx.CanHideLight());
		if (settings.clouds && !night)
			clouds.Draw(renderer, cam, atmosphere.fogColor);
		bodies.Draw(renderer, cam, *world, corpses, *surface, atmosphere, local ? local->GetId() : -1,
		            shownDistance);
		effects->DrawFalling(renderer, cam);
		AddGrenades(renderer, cam);
		// what shines on its own: at night, it comes on top of the rest
		const auto addBright = [&] {
			effects->DrawTrails(renderer, night && !gfx.CanHideLight());
			if (local)
				AddBlockCursor(renderer);
		};
		if (!night)
			addBright();
		Solids solids = renderer.Get();
		effects->AddPieces(solids);
		gfx.Scene(worldView->GetScene(), solids);
		if (night)
			renderer.KeepLit();
		else
			renderer.Clear();
		if (hasSpot && !night)
			gfx.Spotlight(spot);
		static std::vector<SolidVertex> lit;
		lit.clear();
		flashes.AddTriangles(lit, *world->GetMap(), *surface, cam, atmosphere, gfx.CanHideLight());
		flashlights.AddTriangles(lit, cam, *world, atmosphere, local ? local->GetId() : -1,
		                         gfx.CanHideLight());
		if (night) {
			addBright();
			Solids bright = renderer.Get();
			effects->AddSparks(bright);
			gfx.Darken(worldView->GetScene(), hasSpot ? &spot : nullptr, lit.data(),
			           static_cast<int>(lit.size()), bright);
			renderer.Clear();
		} else if (!lit.empty()) {
			gfx.Shine(lit.data(), static_cast<int>(lit.size()));
		}
		flashlights.DrawLamps(gfx, cam, {*world, bodies, corpses, local ? local->GetId() : -1},
		                      atmosphere);
		effects->DrawSmoke(gfx, cam, atmosphere);
		DrawInWorld(gfx, cam, atmosphere);

		if (local) {
			const Vector3 muzzle = viewWeapon->GetMuzzlePosition();
			if (night)
				// what is close to the lamp gets little of its beam
				renderer.SetLight(surface->LampsAt(muzzle) + flashlights.CloseLight());
			else
				renderer.SetLight(heldLight + flashes.LightAt(muzzle) * .5f);
			renderer.SetDepth(ModelRenderer::HeldDepth);
			viewWeapon->Draw(renderer, *local);
			DrawMuzzleFlash(gfx, cam);
			gfx.Held(renderer.Get());
			renderer.Clear();
		}

		if (settings.glow)
			gfx.Glow(0.25f);
		if (settings.lensFlare && !night)
			lensFlare.Draw(gfx, cam);
		if (settings.motionBlur)
			gfx.Trail(0.4f);

		hudState.aimDownState = viewWeapon->GetAimDownState();
		hudState.showSpeed = settings.showSpeed;
		hudState.wide = settings.IsWide();
		hudState.nextGun = Settings::GunNames[settings.nextGun];
		hudState.showItems =
		  local && (viewWeapon->IsChangingTool(*local) ||
		            (local->IsToolWeapon() && (local->GetWeapon().IsReloading() ||
		                                       local->IsAwaitingReloadCompletion())));
		hud->Draw(gfx, *world, IsPlaying() ? GetLocalPlayer() : nullptr, GetViewpoint(), hudState);
		DrawScreens(gfx);
		menu.Draw(gfx, settings);
	}

	MapViewpoint Game::GetViewpoint() {
		MapViewpoint v;
		Player *const local = GetLocalPlayer(), *const shown = GetWatchedPlayer();
		v.team = local ? local->GetTeamId() : 2;
		v.position = shown ? shown->GetPosition() : freePosition;
		v.front = shown && (shown == local || !IsPlaying())
		            ? shown->GetFront2D()
		            : MakeVector3(cosf(yaw), sinf(yaw), 0.f);
		v.color = shown ? shown->GetColor() : IntVector3::Make(200, 200, 200);
		v.player = shown ? shown->GetId() : -1;
		AddMapMarks(v.marks);
		v.tracers = &mapTracers;
		return v;
	}
} // namespace ps2
