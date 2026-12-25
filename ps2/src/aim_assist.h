// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/World.h>

#include "atmosphere.h"

namespace ps2 {
	/**
	 * Makes up a little for aiming with a stick: the view turns more slowly while the
	 * crosshair passes over an enemy. It never turns by itself, so somebody who does not
	 * touch the stick gets no help. The desktop version has no such thing.
	 */
	class AimAssist {
	public:
		void Reset() { amount = 0.f; }
		/**
		 * How much slower to turn, 0 to 1 of the most, for a player who looks along `front`.
		 * `zoom` is above 1 while aiming with a gun. `air` is what the player sees through.
		 */
		float Update(float dt, spades::client::World &world, spades::client::Player &player,
		             spades::Vector3 front, float zoom, const Atmosphere &air);

	private:
		float amount = 0.f;

		static float GetTarget(spades::client::World &world, spades::client::Player &player,
		                       spades::Vector3 front, float zoom, const Atmosphere &air);
	};
} // namespace ps2
