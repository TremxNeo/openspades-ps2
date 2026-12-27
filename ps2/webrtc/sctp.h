// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>

namespace webrtc {
	/**
	 * As much of SCTP (RFC 9260) as WebRTC's data channels need (RFC 8831): a single
	 * association with one path, whose packets something else encrypts and carries. Messages
	 * that need not arrive (RFC 3758) are given up instead of being sent again.
	 */
	class Sctp {
	public:
		struct Events {
			/** A packet for the other side. */
			std::function<void(const uint8_t *data, std::size_t size)> send;
			std::function<void(int stream, uint32_t kind, const std::string &message)> message;
			std::function<void()> open;
			/** By the other side, or because it does not answer. */
			std::function<void()> closed;
		};
		/** The largest packet, so that it fits into the smallest path with everything around it. */
		enum { MaxPacket = 1200, NumStreams = 256, Window = 128 * 1024 };

		/** `random` returns 32 random bits. Times are in milliseconds. */
		Sctp(Events events, const std::function<uint32_t()> &random);

		/** Both sides do this, and it does not matter who comes first. */
		void Connect(uint64_t now);
		void Receive(const uint8_t *data, std::size_t size, uint64_t now);
		/** Whatever is due. */
		void Update(uint64_t now);
		/** `retries`: how often a lost message is sent again, or -1 if it has to arrive. */
		bool Send(int stream, uint32_t kind, const void *data, std::size_t size, bool ordered,
		          int retries, uint64_t now);
		/** Says goodbye. Nothing is called after this. */
		void Abort();

		bool IsOpen() const { return state == State::Open; }
		/** What waits to be sent, or to be confirmed. */
		std::size_t GetBufferedAmount(int stream) const;

	private:
		enum class State { Closed, Waiting, Echoed, Open };
		struct Outgoing {
			uint32_t tsn;
			uint16_t stream, ssn;
			uint32_t kind;
			uint8_t flags;
			int retries;
			std::string data;
			int timesSent = 0, timesMissed = 0;
			uint64_t sentAt = 0;
			bool acknowledged = false, lost = false, abandoned = false;
			bool IsInFlight() const { return timesSent && !acknowledged && !lost && !abandoned; }
		};
		struct Incoming {
			uint16_t stream, ssn;
			uint32_t kind;
			uint8_t flags;
			std::string data;
			/** Kept until everything before it is here, so that it is not taken twice. */
			bool delivered = false;
		};
		struct Before {
			bool operator()(uint32_t a, uint32_t b) const {
				return static_cast<int32_t>(a - b) < 0;
			}
		};
		class Packet;

		Events events;
		State state = State::Closed;
		uint32_t ownTag, peerTag = 0, cookieSecret[2];
		bool peerForwards = false;

		std::deque<Outgoing> outgoing;
		uint32_t nextTsn, confirmed;
		uint16_t nextSsn[NumStreams] = {};
		uint32_t peerWindow = 0;
		std::size_t congestionWindow = 4404, slowStart = Window, partlyConfirmed = 0;
		/** Loss before this one has been answered with a smaller window already. */
		uint32_t recoverUntil = 0;
		bool recovering = false;

		std::map<uint32_t, Incoming, Before> incoming;
		uint32_t received = 0;
		uint16_t expectedSsn[NumStreams] = {};
		std::size_t bufferedIn = 0;
		int unconfirmedPackets = 0;
		bool sackNow = false;
		uint64_t sackAt = 0;

		std::string cookie;
		uint64_t timerAt = 0;
		int timeouts = 0;
		double smoothTrip = 0., tripVariation = 0.;
		uint64_t patience = 1000;

		void SendInit();
		void SendInitAck(uint32_t tag);
		void SendCookie();
		void ReadInit(const uint8_t *chunk, std::size_t size, bool isAck, uint64_t now);
		void ReadData(const uint8_t *chunk, std::size_t size);
		void ReadSack(const uint8_t *chunk, std::size_t size, uint64_t now);
		void ReadForward(const uint8_t *chunk, std::size_t size);
		void Establish(uint64_t now);
		void AdvanceReceived();
		void Deliver();
		void SendSack();
		void SendForward();
		/** Whatever the windows allow. */
		void Flush(uint64_t now);
		void Abandon(uint32_t tsn);
		/** Gives up what must not be sent again, and marks the rest. */
		void Lose(Outgoing &chunk);
		std::size_t GetInFlight() const;
		void MeasureTrip(double milliseconds);
		void Close(bool tell);
	};
} // namespace webrtc
