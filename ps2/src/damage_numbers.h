// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <vector>

#include <Core/Math.h>

#include "camera.h"
#include "gfx.h"

namespace ps2 {
	/**
	 * How much the local player's hits have hurt others, as numbers that rise from them. They
	 * look and move like those of ZeroSpades (https://github.com/siecvi/zerospades).
	 */
	class DamageNumbers {
	public:
		/**
		 * Hits on the same player between two calls of `Update` make one number, as with the
		 * pellets of a shotgun. Less than zero is a heal.
		 */
		void Add(int playerId, int amount, spades::Vector3 position);
		void Update(float dt);
		void Draw(Gfx &gfx, const Camera &cam, bool wide) const;
		void Clear() { numbers.clear(); }

	private:
		/** From here on, a number is a special one. */
		static constexpr int Critical = 100;
		struct Number {
			int playerId, amount;
			spades::Vector3 position, velocity;
			float age, timeLeft;
			bool complete;
		};
		std::vector<Number> numbers;
	};
} // namespace ps2
