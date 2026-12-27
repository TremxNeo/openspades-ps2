// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

namespace ps2 {
	/**
	 * How much time the game lets pass. In an emulator that cannot keep up, everything
	 * becomes slow motion, and with fast-forward everybody else does. The console's own
	 * clock goes along with that, so the game would not notice. But a server sends the time
	 * of its clock along with its packets, and online, that is the one that counts.
	 */
	class Pace {
	public:
		/**
		 * What both clocks said when a packet came, in milliseconds. The server's starts
		 * again after 65535. `connection` is another number for each server.
		 */
		void Add(unsigned connection, uint16_t server, uint32_t own);
		/**
		 * Has to come once per frame. Returns how many seconds should pass in the game after
		 * `elapsed` seconds of the own clock, which now says `own`: never more than `longest`.
		 * With a server, they do not add up to more than what passes there, apart from
		 * `Slack` and `Drift`.
		 */
		float Advance(float elapsed, uint32_t own, float longest);

		/**
		 * Seconds that pass while the own clock counts one: 1 on a console, or if there is
		 * no server to ask, and 2 in an emulator at half speed.
		 */
		float Get() const { return pace > 1.08f || pace < 0.92f ? pace : 1.f; }

		/**
		 * How many seconds the game can be ahead of the server until it slows down, and when
		 * it has nearly stopped. Packets that are late look like that, too.
		 */
		static constexpr float Slack = 1.f, Limit = 1.5f;
		/** The part of the time that clocks may differ by for good. */
		static constexpr float Drift = 0.01f;

	private:
		bool known = false;
		unsigned connection = 0;
		uint16_t lastServer = 0;
		uint32_t lastOwn = 0;

		float pace = 1.f;
		/** What `pace` is made from: since when, the server's time since then, and the last result. */
		uint32_t since = 0;
		float passed = 0.f, lastChange = 0.f;

		/** How much later than expected the last packet came, and how many of them in a row did. */
		float late = 0.f;
		int numLate = 0;
		/**
		 * How much more time than on the own clock has passed on the server for sure, at most so
		 * far, compared with now. Only what is new counts, so late packets give nothing.
		 */
		float most = 0.f;
		/** The time that the own clock has missed, and that the game still has to make up for. */
		float missed = 0.f;
		/** When some was missed last, and how often packets come, in seconds. */
		uint32_t lastMissed = 0;
		float interval = 0.5f;

		/** How far the game is ahead of the server, and the least that this has been. */
		float lead = 0.f, leastLead = 0.f;

		void Compare(float gap, float now, uint32_t own);
		void Measure(float now, uint32_t own);
	};
} // namespace ps2
