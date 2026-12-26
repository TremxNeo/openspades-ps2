// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What `client::Client` does around the simulation, which is OpenSpades' own
// `World`, `Player`, `Weapon`, `Grenade` and `GameMap`: controls, camera, sounds,
// effects and the display. `OfflineGame` and `OnlineGame` know who decides what
// happens.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include <Client/IWorldListener.h>
#include <Client/World.h>

#include "aim_assist.h"
#include "assets.h"
#include "atmosphere.h"
#include "audio.h"
#include "bodies.h"
#include "camera.h"
#include "clouds.h"
#include "controls.h"
#include "effects.h"
#include "flashes.h"
#include "flashlights.h"
#include "gfx.h"
#include "hud.h"
#include "lens_flare.h"
#include "map_screen.h"
#include "menu.h"
#include "platform.h"
#include "settings.h"
#include "surface_map.h"
#include "ui.h"
#include "view_weapon.h"
#include "world_view.h"

namespace ps2 {
	class Game : public spades::client::IWorldListener {
	public:
		virtual ~Game();

		/** What only the program around the game can do. */
		enum class Request { None, Leave, EditName, SaveSettings };

		virtual void Update(float dt, const PadState &pad);
		void Render(Gfx &gfx);
		/** Why it is over, if the player did not want that. */
		virtual std::string GetEndReason() const { return ""; }
		/** Returns the last request once. */
		Request TakeRequest() {
			const Request r = request;
			request = Request::None;
			return r;
		}

		/** False while there is no map, or while the map screen hides the world. */
		bool IsWorldShown() const { return hud && !mapScreen.IsOpen(); }
		/** Whether the last picture was one through the sights of a gun. */
		bool IsZoomed() const { return zoomed; }
		bool HasFlashlight() const { return flashlight; }
		/** Whether only lamps and flashes light the map. */
		virtual bool IsNight() const { return false; }
		/** For pictures and videos: nothing but the world and what one has opened. */
		bool IsHudHidden() const { return hudState.hidden; }
		/** Those of other players, and the local player's, if the server switches it. */
		const Flashlights &GetFlashlights() const { return flashlights; }
		/** Has to follow a change of the video mode. */
		void RefreshPictures() {
			if (hud)
				hud->RefreshPictures();
		}
		void ShowNotice(const std::string &text, Hud::AlertType type = Hud::AlertType::Warning) {
			if (hud)
				hud->ShowAlert(text, type, 6.f);
		}
		/** See `Effects::SetBusy`. */
		void SetBusy(float seconds) {
			if (effects)
				effects->SetBusy(seconds);
		}
		/** For display only. The times are in milliseconds per frame. */
		void SetSpeed(int framesPerSecond, float gameTime, float drawTime, int samples,
		              int numFaces) {
			hudState.framesPerSecond = framesPerSecond;
			hudState.gameTime = gameTime;
			hudState.drawTime = drawTime;
			hudState.samples = samples;
			hudState.numFaces = numFaces;
			if (worldView) {
				hudState.numMade = static_cast<int>(worldView->GetNumMade() - numMade);
				numMade = worldView->GetNumMade();
				hudState.freeMemory = static_cast<int>(GetFreeMemory() >> 10);
			}
		}

		bool HasWorld() const { return world != nullptr; }
		spades::client::World &GetWorld() { return *world; }
		/** There has to be one. */
		spades::client::Player &GetPlayer() { return world->GetLocalPlayer().value(); }

	protected:
		Settings &settings;
		Audio &audio;
		std::unique_ptr<spades::client::World> world;
		std::unique_ptr<SurfaceMap> surface;
		std::unique_ptr<Effects> effects;
		MapTracers mapTracers;
		std::unique_ptr<Hud> hud;
		std::unique_ptr<ViewWeapon> viewWeapon;
		Bodies bodies;
		Corpses corpses;
		Hud::State hudState;
		/** What the last picture was drawn with. */
		Camera shownFrom;
		Request request = Request::None;

		/** Shows a new picture, with `Render`, before the game goes on. */
		std::function<void()> redraw;

		Game(Menu::Context context, Settings &settings, const Assets &assets, Audio &audio);

		/** Forgets everything about the old one, which may be the last. */
		void ReplaceWorld(std::unique_ptr<spades::client::World> newWorld);
		/** Gets ready to show the world. Its map and the colour of the fog have to be there. */
		void PrepareWorld();
		bool IsReady() const { return hud != nullptr; }

		/** Null before joining a team. */
		spades::client::Player *GetLocalPlayer() {
			auto p = world ? world->GetLocalPlayer() : stmp::optional<spades::client::Player &>();
			return p ? &*p : nullptr;
		}
		bool IsLocal(spades::client::Player &p) { return &p == GetLocalPlayer(); }
		/** Whether the player is in a team, dead or alive. */
		bool IsPlaying() {
			spades::client::Player *const p = GetLocalPlayer();
			return p && !p->IsSpectator();
		}
		bool IsAlive() { return IsPlaying() && GetPlayer().IsAlive(); }

		/** The local player starts a new life. */
		void PlayerAppeared();
		void SelectTool(spades::client::Player::ToolType tool);
		void SelectColor(int index);
		/** Blocks get the colour of what the player looks at: the E key on a PC. */
		void CopyColor();

		// --- for the one who decides what happens ------------------------------------
		virtual void StepWorld(float dt) = 0;
		/** While there is no world to show. */
		virtual void UpdateWithoutWorld(float, const MenuInput::Buttons &) {}
		virtual void DrawWithoutWorld(Gfx &) {}
		/**
		 * Screens of its own, on top of everything. While one is open, the player
		 * stands still. Returns true if one is open.
		 */
		virtual bool UpdateScreens(float, const MenuInput::Buttons &) { return false; }
		virtual void DrawScreens(Gfx &) {}
		/** In front of the world, and behind what the player holds. */
		virtual void DrawInWorld(Gfx &, const Camera &, const Atmosphere &) {}
		/** What else there is to see on the maps. */
		virtual void AddMapMarks(std::vector<MapMark> &) {}
		/**
		 * May take buttons and sticks away before the player gets them. `busy` if another
		 * screen has them now.
		 */
		virtual void TakeInput(float, PadState &, uint32_t & /* pressed */, bool /* busy */) {}
		virtual void HandleMenu(Menu::Action) = 0;
		/** Of a dead player or a spectator, unless a screen is open. */
		virtual void HandleWaiting(uint32_t pressed) = 0;
		/** Unless SELECT was part of a combination. */
		virtual void SelectPressed() { hudState.showHelp = true; }
		/** The local player has done this. */
		virtual void InputChanged() {}
		virtual void ToolSelected() {}
		virtual void ColorSelected() {}
		virtual void ReloadStarted() {}
		/** How many blocks far one can see. */
		virtual int GetDistance() const { return Settings::Distances[settings.distance]; }
		/** There is something to wait for before the first picture of the world. */
		virtual bool HasToWait() const { return false; }
		/** The local player wants the flashlight on or off. */
		virtual void FlashlightPressed() { SwitchFlashlight(!flashlight, true); }

		/**
		 * Whoever the camera is with, or null if it is free: the local player, or the
		 * one that a dead player or a spectator has chosen.
		 */
		spades::client::Player *GetWatchedPlayer();
		/** Watches the next or previous player who is alive, or nobody. */
		void WatchNext(int step);
		void WatchNobody() { watched = -1; }
		bool IsWatching(spades::client::Player &p) const { return watched == p.GetId(); }

		void Fragments(spades::IntVector3 block, spades::Vector3 towards = spades::MakeVector3(0, 0, 0));
		/** The same for each block around the one where a grenade was. */
		void BlastFragments(spades::IntVector3 center);
		uint32_t GetBlockColor(spades::IntVector3 block);
		/** Where a player who wades stands on the map, but on the water. */
		spades::Vector3 OnWater(spades::client::Player &player);
		void PlayRandom(SoundId first, int count, spades::Vector3 position,
		                SoundParam param = SoundParam());

		void SwitchFlashlight(bool on, bool audible);
		Flashlights flashlights;
		Flashes flashes;

		float yaw = 0.f, pitch = 0.f;
		/** Where the camera is while nobody is watched. */
		spades::Vector3 freePosition, freeVelocity;
		MapScreen mapScreen;
		Menu menu;
		Controls controls;
		AimAssist aimAssist;
		/** Seconds since the player died, for the camera. */
		float deadTime = 0.f;

		// IWorldListener
		void PlayerObjectSet(int) override {}
		void PlayerMadeFootstep(spades::client::Player &) override;
		void PlayerJumped(spades::client::Player &) override;
		void PlayerLanded(spades::client::Player &, bool hurt) override;
		void PlayerFiredWeapon(spades::client::Player &) override;
		void PlayerDryFiredWeapon(spades::client::Player &) override;
		void PlayerReloadingWeapon(spades::client::Player &) override;
		void PlayerReloadedWeapon(spades::client::Player &) override;
		void PlayerEjectedShell(spades::client::Player &) override;
		void PlayerChangedTool(spades::client::Player &) override;
		void PlayerThrewGrenade(spades::client::Player &,
		                        stmp::optional<const spades::client::Grenade &>) override;
		void PlayerMissedSpade(spades::client::Player &) override;
		void PlayerHitBlockWithSpade(spades::client::Player &, spades::Vector3 hitPos,
		                             spades::IntVector3 blockPos,
		                             spades::IntVector3 normal) override;
		void PlayerKilledPlayer(spades::client::Player &killer, spades::client::Player &victim,
		                        KillType) override;
		void PlayerRestocked(spades::client::Player &) override;
		void BulletHitPlayer(spades::client::Player &, HitType, spades::Vector3,
		                     spades::client::Player &,
		                     std::unique_ptr<spades::client::IBulletHitScanState> &) override {}
		void BulletHitBlock(spades::Vector3 hitPos, spades::IntVector3 blockPos,
		                    spades::IntVector3 normal) override;
		void AddBulletTracer(spades::client::Player &, spades::Vector3, spades::Vector3) override;
		void GrenadeExploded(const spades::client::Grenade &) override;
		void GrenadeBounced(const spades::client::Grenade &) override;
		void GrenadeDroppedIntoWater(const spades::client::Grenade &) override;
		void BlocksFell(std::vector<spades::IntVector3>) override;
		void LocalPlayerPulledGrenadePin() override;
		void LocalPlayerHurt(HurtType, bool, spades::Vector3) override;
		void LocalPlayerBuildError(spades::client::BuildFailureReason) override;

	private:
		std::unique_ptr<WorldView> worldView;
		/** The world is about to go, and must not be drawn any more. */
		bool hidden = false;
		Model grenadeModel;
		LensFlare lensFlare;
		Clouds clouds;
		Atmosphere atmosphere;
		/** What `atmosphere` was made for. */
		Atmosphere::Style style;
		int shownDistance = 0;
		/** How many blocks far one can see at least through the sights. */
		static constexpr int LeastZoomed = Settings::Distances[Settings::NumOnlineDistances - 1];
		bool zoomed = false;
		spades::IntVector3 shownFog;
		/** Until the light may follow the colour of the sky again. */
		float fogWait = 0.f;
		/** `WorldView::GetNumMade` a second ago. */
		uint32_t numMade = 0;
		/** The light on what the player holds. */
		spades::Vector3 heldLight;

		MenuInput menuInput;
		uint32_t previousButtons = ~0U;
		/** SELECT is held, and nothing else has been pressed with it yet. */
		bool selectHeld = false;
		/** SELECT and R1: the V key of a PC, for servers that wait for it. */
		bool keyHeld = false;
		int paletteIndex = 3;
		/** Until the right stick moves the colour again. */
		float colorRepeat = 0.f;
		/** RELOAD was pressed. It has to follow the other input. */
		bool wantsReload = false;
		bool flashlight = false;
		/** Seconds since it was switched on. */
		float flashlightTime = 0.f;
		/** It follows the view a little late. */
		spades::Vector3 flashlightFront;
		/** Whether the player knows what to do now that it is dark. */
		bool knowsNight = false;
		SurfaceMap::Light GetSunlight() const {
			return IsNight()            ? SurfaceMap::Light::Night
			       : settings.sunlight ? SurfaceMap::Light::Sun
			                           : SurfaceMap::Light::Plain;
		}
		/** Runs from 1 to 0 after a shot. */
		float fireVibration = 0.f;
		float muzzleFlash = 0.f;
		/** The player whom a dead one or a spectator has chosen, or -1. */
		int watched = -1;

		MapViewpoint GetViewpoint();
		void PrepareAtmosphere(const Camera &cam);
		Camera LookFrom(spades::Vector3 position, float yaw, float pitch, float zoom) const;
		void SelectNextTool(int step);
		/** D-pad down: a tap for the next colour, or hold it and use the right stick. */
		void ChooseColor(float dt, const PadState &pad, uint32_t pressed);
		/** Where one's own flashlight shines. Returns false if nobody would see it. */
		bool GetSpot(const Camera &cam, Gfx::Spot &spot);
		/** SELECT + SQUARE hides the display. SELECT alone counts when it is let go. */
		void HandleSelect(const PadState &pad, uint32_t &pressed);
		void HandleInput(float dt, const PadState &pad, uint32_t pressed);
		void MoveCamera(float dt, const PadState &pad);
		bool CanUseToolNow();
		Camera GetCamera();
		void AddBlockCursor(ModelRenderer &renderer);
		/** Lets the body of somebody who has just died fall. */
		void AddCorpse(spades::client::Player &killer, spades::client::Player &victim, KillType);
		void AddGrenades(ModelRenderer &renderer, const Camera &cam);
		void EjectCasing(spades::client::Player &p);
		void DrawMuzzleFlash(Gfx &gfx, const Camera &cam);
		bool IsUnderRoof(spades::Vector3 position);
		/** The sound of what a player does, which is louder in one's own hands. */
		void PlayTool(spades::client::Player &p, SoundId id, float x, float volume = 1.f);
	};
} // namespace ps2
