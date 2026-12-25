// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/GameMap.h>
#include <Core/Math.h>

#include "iop/echo/echo.h"

namespace ps2 {
	/** What a room does to the sounds in it. */
	struct Echo {
		/** Index into `ECHO_SCALES`. */
		int size = 0;
		/** How strong it is, from 0 to 1 (as loud as the sound). */
		float amount = 0.f;
	};

	/**
	 * Feels for the walls around the listener, as `ALDevice` does: it always looks into random
	 * directions, and remembers the last ones.
	 */
	class Room {
	public:
		Room() { Clear(); }
		void Clear();
		/** Looks into another direction, and into the opposite one. */
		void Look(const spades::client::GameMap &map, spades::Vector3 ear);
		Echo GetEcho();

		/** Whether something is between the listener and a sound, so that it gets dull. */
		static bool IsBlocked(const spades::client::GameMap &map, spades::Vector3 ear,
		                      spades::Vector3 sound);

	private:
		enum { NumLooks = 128 };
		/** Nobody hears an echo of what is farther away. */
		static constexpr float MaxDistance = 40.f;
		/** How far the wall is, or 0 if there is none. */
		float distances[NumLooks];
		/** Whether there also is a wall behind. */
		bool closed[NumLooks];
		int next = 0;
		int size = 0;
	};
} // namespace ps2
