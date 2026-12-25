// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "pace.h"

namespace ps2 {
	namespace {
		// Packets do not always take the same time, so the clocks are only compared after a
		// while. After too long, the server's could have started again more than once.
		constexpr uint32_t Shortest = 2000, Longest = 10000;
		constexpr float MostPace = 6.f, LeastPace = 0.3f;
		static_assert(Longest * MostPace < 65536.f, "too long for the server's clock");
	} // namespace

	void Pace::Add(unsigned newConnection, uint16_t server, uint32_t own) {
		const uint32_t passed = own - lastOwn;
		const bool same = known && newConnection == connection && passed <= Longest;
		if (same && passed < Shortest)
			return;
		if (same) {
			const float now = static_cast<float>(static_cast<uint16_t>(server - lastServer)) /
			                  static_cast<float>(passed);
			if (now >= LeastPace && now <= MostPace)
				pace += (now - pace) * 0.6f;
		} else if (newConnection != connection) {
			pace = 1.f;
		}
		known = true;
		connection = newConnection;
		lastServer = server;
		lastOwn = own;
	}

	void Pace::Update(uint32_t own) {
		if (known && own - lastOwn > Longest * 2) {
			known = false;
			pace = 1.f;
		}
	}
} // namespace ps2
