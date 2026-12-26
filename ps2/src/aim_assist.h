// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/World.h>

#include "atmosphere.h"

namespace ps2 {
	/**
	 * Makes up a little for aiming with a stick: the view turns more slowly while the
	 * crosshair passes over an enemy. It never turns by itself, so somebody who does not
	 * touch the stick gets no help. But whoever turns along with an enemy who walks by is
	 * not held back: only what is faster than the enemy slows down. The desktop version has
	 * no such thing.
	 */
	class AimAssist {
	public:
		void Reset() {
			amount = 0.f;
			help = Help();
		}
		struct Help {
			/** How much slower to turn, 0 to 1. */
			float slower = 0.f;
			/** How fast the enemy passes by, in radians per second to the right and down. */
			float yaw = 0.f, pitch = 0.f;
		};
		/**
		 * For a player who looks along `front`. `zoom` is above 1 while aiming with a gun.
		 * `air` is what the player sees through, and `strength` is `Settings::assist`.
		 */
		Help Update(float dt, spades::client::World &world, spades::client::Player &player,
		             spades::Vector3 front, float zoom, const Atmosphere &air, int strength);
		/** `Help::slower` with the crosshair on an enemy. */
		static float MostFor(int strength);

	private:
		float amount = 0.f;
		Help help;

		/** How much the crosshair is on somebody, 0 to 1. Says in `help` how fast they pass. */
		float GetTarget(spades::client::World &world, spades::client::Player &player,
		                spades::Vector3 front, float zoom, const Atmosphere &air, int strength);
	};
} // namespace ps2
