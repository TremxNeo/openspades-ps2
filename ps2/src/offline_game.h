// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>

#include "game.h"

namespace ps2 {
	/** One player alone, with the rules that a server has otherwise. */
	class OfflineGame : public Game {
	public:
		OfflineGame(const unsigned char *vxl, std::size_t size, Settings &settings,
		            const Assets &assets, Audio &audio);

		bool IsNight() const override { return settings.offlineNight; }

	protected:
		void StepWorld(float dt) override;
		void HandleMenu(Menu::Action) override;
		void HandleWaiting(uint32_t pressed) override;
		int GetDistance() const override { return Settings::Distances[settings.offlineDistance]; }

		void PlayerLanded(spades::client::Player &, bool hurt) override;
		void PlayerReloadedWeapon(spades::client::Player &) override;
		void GrenadeExploded(const spades::client::Grenade &) override;
		void LocalPlayerBlockAction(spades::IntVector3, BlockActionType) override;
		void LocalPlayerCreatedLineBlock(spades::IntVector3, spades::IntVector3) override;

	private:
		/** The damage done during `World::Advance`, which may not end the player's life. */
		int fallDamage = 0, blastDamage = 0;
		spades::Vector3 blastPosition;
		/** How fast the player falls. */
		float fallSpeed = 0.f;

		void Spawn();
		void Hurt(int damage, KillType type, spades::Vector3 source);
	};
} // namespace ps2
