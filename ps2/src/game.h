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

#include "render.h"

namespace ps2 {
	enum Button : uint32_t {
		ButtonSelect = 1 << 0,
		ButtonL3 = 1 << 1,
		ButtonR3 = 1 << 2,
		ButtonStart = 1 << 3,
		ButtonUp = 1 << 4,
		ButtonRight = 1 << 5,
		ButtonDown = 1 << 6,
		ButtonLeft = 1 << 7,
		ButtonL2 = 1 << 8,
		ButtonR2 = 1 << 9,
		ButtonL1 = 1 << 10,
		ButtonR1 = 1 << 11,
		ButtonTriangle = 1 << 12,
		ButtonCircle = 1 << 13,
		ButtonCross = 1 << 14,
		ButtonSquare = 1 << 15,
	};

	/** A DualShock 2 as the game sees it. Sticks run -1..1, +y is down. */
	struct PadState {
		uint32_t buttons = 0;
		float lx = 0.f, ly = 0.f, rx = 0.f, ry = 0.f;
		bool connected = true;
	};

	class Game : public spades::client::IWorldListener {
	public:
		Game(const unsigned char *vxl, std::size_t size);
		~Game();

		void Update(float dt, const PadState &pad);
		void Render(uint32_t *fb);
		void SetFramesPerSecond(int v) { fps = v; }

		spades::client::World &GetWorld() { return *world; }
		spades::client::Player &GetPlayer();

	private:
		std::unique_ptr<spades::client::World> world;

		float yaw = 0.f, pitch = 0.f;
		uint32_t previousButtons = 0;
		/** Highest solid block on the map (z grows downwards), for the renderer. */
		int topZ = 63;
		int paletteIndex = 3;
		int fps = 0;
		bool help = false;
		bool padConnected = true;
		float helpHint = 8.f;
		float flash = 0.f;
		const char *message = nullptr;
		float messageTime = 0.f;

		void Spawn();
		void SelectColor(int index);
		void ShowMessage(const char *text);
		void DrawHud(uint32_t *fb, const Camera &cam);
		void DrawBlockOutlines(uint32_t *fb, const Camera &cam);

		// IWorldListener
		void PlayerObjectSet(int) override {}
		void PlayerMadeFootstep(spades::client::Player &) override {}
		void PlayerJumped(spades::client::Player &) override {}
		void PlayerLanded(spades::client::Player &, bool) override {}
		void PlayerFiredWeapon(spades::client::Player &) override;
		void PlayerDryFiredWeapon(spades::client::Player &) override {}
		void PlayerReloadingWeapon(spades::client::Player &) override {}
		void PlayerReloadedWeapon(spades::client::Player &) override {}
		void PlayerChangedTool(spades::client::Player &) override {}
		void PlayerThrewGrenade(spades::client::Player &,
		                        stmp::optional<const spades::client::Grenade &>) override {}
		void PlayerMissedSpade(spades::client::Player &) override {}
		void PlayerHitBlockWithSpade(spades::client::Player &, spades::Vector3, spades::IntVector3,
		                             spades::IntVector3) override {}
		void PlayerKilledPlayer(spades::client::Player &, spades::client::Player &,
		                        KillType) override {}
		void PlayerRestocked(spades::client::Player &) override {}
		void BulletHitPlayer(spades::client::Player &, HitType, spades::Vector3,
		                     spades::client::Player &,
		                     std::unique_ptr<spades::client::IBulletHitScanState> &) override {}
		void BulletHitBlock(spades::Vector3, spades::IntVector3, spades::IntVector3) override {}
		void AddBulletTracer(spades::client::Player &, spades::Vector3, spades::Vector3) override {}
		void GrenadeExploded(const spades::client::Grenade &) override;
		void GrenadeBounced(const spades::client::Grenade &) override {}
		void GrenadeDroppedIntoWater(const spades::client::Grenade &) override {}
		void BlocksFell(std::vector<spades::IntVector3>) override;
		void LocalPlayerPulledGrenadePin() override {}
		void LocalPlayerBlockAction(spades::IntVector3, BlockActionType) override;
		void LocalPlayerCreatedLineBlock(spades::IntVector3, spades::IntVector3) override;
		void LocalPlayerHurt(HurtType, bool, spades::Vector3) override {}
		void LocalPlayerBuildError(spades::client::BuildFailureReason) override;
	};
} // namespace ps2
