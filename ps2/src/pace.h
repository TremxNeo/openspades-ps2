// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

namespace ps2 {
	/**
	 * How fast time really passes. In an emulator that cannot keep up, everything becomes
	 * slow motion, and the console's own clock with it, so the game would not notice. But a
	 * server sends the time of its clock along with its packets.
	 */
	class Pace {
	public:
		/**
		 * What both clocks said when a packet came, in milliseconds. The server's starts
		 * again after 65535. `connection` is another number for each server.
		 */
		void Add(unsigned connection, uint16_t server, uint32_t own);
		/** Forgets what is too old. Has to come once per frame. */
		void Update(uint32_t own);

		/**
		 * Seconds that pass while the own clock counts one: 1 on a console, or if there is
		 * no server to ask, and 2 in an emulator at half speed.
		 */
		float Get() const { return pace > 1.08f || pace < 0.92f ? pace : 1.f; }

	private:
		bool known = false;
		unsigned connection = 0;
		uint16_t lastServer = 0;
		uint32_t lastOwn = 0;
		float pace = 1.f;
	};
} // namespace ps2
