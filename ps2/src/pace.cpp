// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "pace.h"

#include <algorithm>
#include <cmath>

namespace ps2 {
	namespace {
		/** Packets do not always take the same time, so `pace` needs some of it, in ms. */
		constexpr uint32_t Shortest = 1000;
		/** After this much silence, the server is gone. */
		constexpr uint32_t Longest = 20000;
		constexpr float MostPace = 6.f, LeastPace = 0.02f;
		/** The server's clock starts again after so many seconds. */
		constexpr float Round = 65.536f;
	} // namespace

	void Pace::Add(unsigned newConnection, uint16_t server, uint32_t own) {
		if (!known || newConnection != connection) {
			*this = Pace();
			known = true;
			connection = newConnection;
			lastServer = server;
			lastOwn = since = own;
			return;
		}
		float now = static_cast<float>(static_cast<uint16_t>(server - lastServer)) * 0.001f;
		now += floorf((unheard - now) / Round + 0.5f) * Round;
		lastServer = server;
		lastOwn = own;

		// A packet can be late, but never early. If one after the other is late, that is how
		// it is now.
		const float early = now - unheard;
		numLate = early > 0.f ? 0 : std::min(numLate + 1, 4);
		const float believed = early > 0.f ? 1.f : 0.25f * static_cast<float>(numLate);
		lead -= early * believed;
		unheard = early * (believed - 1.f);

		passed += now;
		const uint32_t time = own - since;
		if (time < Shortest)
			return;
		const float change = std::max(LeastPace, std::min(passed / (static_cast<float>(time) * 0.001f),
		                                                  MostPace)) - pace;
		// A large change has to show twice, or it was only the network.
		const bool sure = fabsf(change) > 0.25f && change * lastChange > 0.f && fabsf(lastChange) > 0.25f;
		// Without that, one does not leave what `Get` takes for the normal speed.
		pace += sure ? change * 0.8f : std::max(-0.07f, std::min(change * 0.2f, 0.07f));
		lastChange = change;
		since = own;
		passed = 0.f;
	}

	float Pace::Advance(float elapsed, uint32_t own, float most) {
		if (known && own - lastOwn > Longest)
			*this = Pace();
		if (!known)
			return std::min(elapsed, most);

		const float there = elapsed * Get();
		const float over = lead - leastLead - Slack;
		const float brake = std::max(1.f - std::max(over, 0.f) / (Limit - Slack), 0.03f);
		const float here = std::min(there * brake, most);
		unheard += there;
		lead += here - there;
		leastLead = std::min(leastLead + there * Drift, lead);
		return here;
	}
} // namespace ps2
