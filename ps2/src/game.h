// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// One offline session. The simulation is OpenSpades' own `World`, `Player`,
// `Weapon`, `Grenade` and `GameMap`; this class is what the server and
// `client::Client` do around them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include <Client/IWorldListener.h>
#include <Client/World.h>

#include "assets.h"
#include "atmosphere.h"
#include "audio.h"
#include "camera.h"
#include "controls.h"
#include "effects.h"
#include "gfx.h"
#include "hud.h"
#include "lens_flare.h"
#include "map_screen.h"
#include "menu.h"
#include "settings.h"
#include "surface_map.h"
#include "view_weapon.h"
#include "world_view.h"

namespace ps2 {
	class Game : public spades::client::IWorldListener {
	public:
		Game(const unsigned char *vxl, std::size_t size, const Assets &assets, Audio &audio);
		~Game();

		void Update(float dt, const PadState &pad);
		void Render(Gfx &gfx);
		Settings &GetSettings() { return settings; }
		/** False while the map screen hides the world. */
		bool IsWorldShown() const { return !mapScreen.IsOpen(); }
		/** Has to follow a change of the video mode. */
		void RefreshPictures() { hud->RefreshPictures(); }
		void ShowNotice(const char *text) { hud->ShowAlert(text, Hud::AlertType::Warning, 8.f); }
		/** For display only. The times are in milliseconds per frame. */
		void SetSpeed(int framesPerSecond, float gameTime, float drawTime, int samples) {
			hudState.framesPerSecond = framesPerSecond;
			hudState.gameTime = gameTime;
			hudState.drawTime = drawTime;
			hudState.samples = samples;
		}

		spades::client::World &GetWorld() { return *world; }
		spades::client::Player &GetPlayer();

	private:
		Audio &audio;
		std::unique_ptr<spades::client::World> world;
		std::unique_ptr<SurfaceMap> surface;
		std::unique_ptr<WorldView> worldView;
		std::unique_ptr<ViewWeapon> viewWeapon;
		std::unique_ptr<Effects> effects;
		std::unique_ptr<Hud> hud;
		std::unique_ptr<Model> grenadeModel;
		LensFlare lensFlare;
		Atmosphere atmosphere;
		/** What `atmosphere` was made for. */
		Atmosphere::Style style;
		int shownDistance = 0;
		/** The light on what the player holds. */
		spades::Vector3 heldLight;
		Hud::State hudState;

		float yaw = 0.f, pitch = 0.f;
		Settings settings;
		Controls controls{settings};
		Menu menu;
		MapScreen mapScreen;
		uint32_t previousButtons = 0;
		int paletteIndex = 3;
		/** Until the right stick moves the colour again. */
		float colorRepeat = 0.f;
		bool flashlight = false;
		/** Seconds since it was switched on. */
		float flashlightTime = 0.f;
		/** It follows the view a little late. */
		spades::Vector3 flashlightFront;
		/** Runs from 1 to 0 after a shot. */
		float fireVibration = 0.f;
		float muzzleFlash = 0.f;
		float deadTime = 0.f;

		// Damage is applied after the simulation step that caused it.
		float fallSpeed = 0.f;
		int fallDamage = 0, blastDamage = 0;
		spades::Vector3 blastPosition;

		void Spawn();
		void PrepareAtmosphere(const Camera &cam);
		void SelectColor(int index);
		void SelectTool(int step);
		/** D-pad down: a tap for the next colour, or hold it and use the right stick. */
		void ChooseColor(float dt, const PadState &pad, uint32_t pressed);
		void DrawFlashlight(Gfx &gfx, const Camera &cam);
		void HandleInput(float dt, const PadState &pad, uint32_t pressed);
		bool CanUseToolNow();
		void Hurt(int damage, KillType type, spades::Vector3 source);
		Camera GetCamera();
		void AddBlockCursor(ModelRenderer &renderer);
		void AddGrenades(ModelRenderer &renderer, const Camera &cam);
		void DrawMuzzleFlash(Gfx &gfx, const Camera &cam);
		void PlayRandom(SoundId first, int count, spades::Vector3 position,
		                SoundParam param = SoundParam());
		uint32_t GetBlockColor(spades::IntVector3 block);

		// IWorldListener
		void PlayerObjectSet(int) override {}
		void PlayerMadeFootstep(spades::client::Player &) override;
		void PlayerJumped(spades::client::Player &) override;
		void PlayerLanded(spades::client::Player &, bool hurt) override;
		void PlayerFiredWeapon(spades::client::Player &) override;
		void PlayerDryFiredWeapon(spades::client::Player &) override;
		void PlayerReloadingWeapon(spades::client::Player &) override;
		void PlayerReloadedWeapon(spades::client::Player &) override;
		void PlayerChangedTool(spades::client::Player &) override {}
		void PlayerThrewGrenade(spades::client::Player &,
		                        stmp::optional<const spades::client::Grenade &>) override;
		void PlayerMissedSpade(spades::client::Player &) override;
		void PlayerHitBlockWithSpade(spades::client::Player &, spades::Vector3 hitPos,
		                             spades::IntVector3 blockPos,
		                             spades::IntVector3 normal) override;
		void PlayerKilledPlayer(spades::client::Player &, spades::client::Player &,
		                        KillType) override {}
		void PlayerRestocked(spades::client::Player &) override;
		void BulletHitPlayer(spades::client::Player &, HitType, spades::Vector3,
		                     spades::client::Player &,
		                     std::unique_ptr<spades::client::IBulletHitScanState> &) override {}
		void BulletHitBlock(spades::Vector3 hitPos, spades::IntVector3 blockPos,
		                    spades::IntVector3 normal) override;
		void AddBulletTracer(spades::client::Player &, spades::Vector3, spades::Vector3) override {}
		void GrenadeExploded(const spades::client::Grenade &) override;
		void GrenadeBounced(const spades::client::Grenade &) override;
		void GrenadeDroppedIntoWater(const spades::client::Grenade &) override;
		void BlocksFell(std::vector<spades::IntVector3>) override;
		void LocalPlayerPulledGrenadePin() override;
		void LocalPlayerBlockAction(spades::IntVector3, BlockActionType) override;
		void LocalPlayerCreatedLineBlock(spades::IntVector3, spades::IntVector3) override;
		void LocalPlayerHurt(HurtType, bool, spades::Vector3) override;
		void LocalPlayerBuildError(spades::client::BuildFailureReason) override;
	};
} // namespace ps2
