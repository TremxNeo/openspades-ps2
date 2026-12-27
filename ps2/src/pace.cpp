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

		/**
		 * For each second of the own clock, this much can be missed. More is no slow motion but a
		 * pause, and nobody should run faster after one.
		 */
		constexpr float MostMissed = 2.f;
		/** And never more than this at once. */
		constexpr float MostLeft = 0.6f;
		/** Packets that are up to this late give nothing when the next ones are in time again. */
		constexpr float MostLate = 5.f;
		/** Missed time is made up for within this part of the time between two packets. */
		constexpr float Spread = 0.6f, LeastSpread = 0.12f;
		/** What `most` forgets, in case the own clock is a little faster than the server's. */
		constexpr float Forget = 0.002f;
	} // namespace

	void Pace::Add(unsigned newConnection, uint16_t server, uint32_t own) {
		if (!known || newConnection != connection) {
			*this = Pace();
			known = true;
			connection = newConnection;
			lastServer = server;
			lastOwn = since = lastMissed = own;
			return;
		}
		const float gap = static_cast<float>(own - lastOwn) * 0.001f;
		float now = static_cast<float>(static_cast<uint16_t>(server - lastServer)) * 0.001f;
		now += floorf((gap * pace - now) / Round + 0.5f) * Round;
		lastServer = server;
		lastOwn = own;
		interval += (std::min(gap, 1.f) - interval) * 0.1f;
		Compare(gap * std::min(Get(), 1.f), now, own);
		Measure(now, own);
	}

	/**
	 * Since the last packet, `now` seconds have passed on the server, and `gap` on the own clock,
	 * or fewer if that is known to be too fast.
	 */
	void Pace::Compare(float gap, float now, uint32_t own) {
		// A packet can be late, but never early. If one after the other is late, that is how
		// it is now.
		late += gap - now;
		if (late > 0.f) {
			numLate = std::min(numLate + 1, 4);
			const float believed = late * 0.25f * static_cast<float>(numLate);
			late -= believed;
			lead += believed;
			most = std::min(most + believed, MostLate);
			return;
		}
		numLate = 0;
		lead += late;
		most += late;
		late = 0.f;
		if (most < 0.f) {
			const float time = static_cast<float>(own - lastMissed) * 0.001f;
			missed = std::min(missed + std::min(-most, time * MostMissed), MostLeft);
			lastMissed = own;
			most = 0.f;
		}
	}

	void Pace::Measure(float now, uint32_t own) {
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

	float Pace::Advance(float elapsed, uint32_t own, float longest) {
		if (known && own - lastOwn > Longest)
			*this = Pace();
		if (!known)
			return std::min(elapsed, longest);

		// Slow motion is not made up for by what `pace` says, which is always a bit behind. When
		// the emulator got faster again, others would see somebody who runs at twice the speed.
		// Only time that is gone for sure counts.
		const float more = missed * std::min(elapsed / std::max(Spread * interval, LeastSpread), 1.f);
		missed -= more;
		most = std::max(most - Forget * elapsed, 0.f);

		const float over = lead - leastLead - Slack;
		const float brake = std::max(1.f - std::max(over, 0.f) / (Limit - Slack), 0.03f);
		const float there = elapsed * std::min(Get(), 1.f);
		const float here = std::min((there + more) * brake, longest);
		lead += here - there;
		leastLead = std::min(leastLead + elapsed * Drift, lead);
		return here;
	}
} // namespace ps2
