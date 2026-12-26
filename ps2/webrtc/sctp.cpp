// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "sctp.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace webrtc {
	namespace {
		enum Chunk {
			Data = 0,
			Init = 1,
			InitAck = 2,
			Sack = 3,
			Heartbeat = 4,
			HeartbeatAck = 5,
			AbortChunk = 6,
			Shutdown = 7,
			ShutdownAck = 8,
			CookieEcho = 10,
			CookieAck = 11,
			ShutdownComplete = 14,
			ForwardTsn = 192
		};
		enum Parameter { StateCookie = 7, SupportedExtensions = 0x8008, ForwardTsnSupported = 0xc000 };
		enum DataFlags { Ending = 1, Beginning = 2, Unordered = 4 };
		enum { Port = 5000, HeaderSize = 12, DataHeaderSize = 16 };
		enum { MaxTimeouts = 8, LeastPatience = 300, MostPatience = 8000, SackDelay = 100 };
		enum { MaxQueued = 256 * 1024 };

		bool IsBefore(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) < 0; }

		uint32_t Get16(const uint8_t *p) { return p[0] << 8 | p[1]; }
		uint32_t Get32(const uint8_t *p) { return Get16(p) << 16 | Get16(p + 2); }

		/** CRC32c, from the lowest bit. */
		uint32_t Checksum(const uint8_t *data, std::size_t size) {
			static uint32_t table[256];
			if (!table[1])
				for (uint32_t i = 0; i < 256; i++) {
					uint32_t c = i;
					for (int bit = 0; bit < 8; bit++)
						c = (c >> 1) ^ ((c & 1) ? 0x82f63b78U : 0U);
					table[i] = c;
				}
			uint32_t c = ~0U;
			for (std::size_t i = 0; i < size; i++)
				// the checksum counts as 0 itself
				c = (c >> 8) ^ table[(c ^ (i >= 8 && i < 12 ? 0 : data[i])) & 0xff];
			return ~c;
		}
	} // namespace

	class Sctp::Packet {
		std::string bytes;
		std::size_t chunk = 0;

	public:
		explicit Packet(uint32_t tag) {
			Put16(Port);
			Put16(Port);
			Put32(tag);
			Put32(0);
		}
		void Put8(uint32_t v) { bytes += static_cast<char>(v); }
		void Put16(uint32_t v) {
			Put8(v >> 8);
			Put8(v);
		}
		void Put32(uint32_t v) {
			Put16(v >> 16);
			Put16(v);
		}
		void Put(const std::string &s) { bytes += s; }
		void Begin(int type, int flags = 0) {
			chunk = bytes.size();
			Put8(type);
			Put8(flags);
			Put16(0);
		}
		void End() {
			const std::size_t size = bytes.size() - chunk;
			bytes[chunk + 2] = static_cast<char>(size >> 8);
			bytes[chunk + 3] = static_cast<char>(size);
			while (bytes.size() & 3)
				Put8(0);
		}
		std::size_t GetSize() const { return bytes.size(); }
		bool IsEmpty() const { return bytes.size() == HeaderSize; }
		void Send(const Events &events) {
			const uint32_t sum =
			  Checksum(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
			for (int i = 0; i < 4; i++)
				bytes[8 + i] = static_cast<char>(sum >> (8 * i));
			events.send(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
		}
	};

	Sctp::Sctp(Events e, const std::function<uint32_t()> &random) : events(std::move(e)) {
		do {
			ownTag = random();
		} while (!ownTag);
		nextTsn = random();
		confirmed = nextTsn - 1;
		cookieSecret[0] = random();
		cookieSecret[1] = random();
	}

	void Sctp::Connect(uint64_t now) {
		if (state != State::Closed)
			return;
		state = State::Waiting;
		timerAt = now + patience;
		SendInit();
	}

	// --- the start ----------------------------------------------------------------

	namespace {
		template <class P> void PutExtensions(P &p) {
			p.Put16(ForwardTsnSupported);
			p.Put16(4);
			p.Put16(SupportedExtensions);
			p.Put16(5);
			p.Put8(ForwardTsn);
			for (int i = 0; i < 3; i++)
				p.Put8(0);
		}
	} // namespace

	void Sctp::SendInit() {
		Packet p(0);
		p.Begin(Init);
		p.Put32(ownTag);
		p.Put32(Window);
		p.Put16(NumStreams);
		p.Put16(NumStreams);
		p.Put32(confirmed + 1);
		PutExtensions(p);
		p.End();
		p.Send(events);
	}

	void Sctp::SendInitAck(uint32_t tag) {
		Packet p(tag);
		p.Begin(InitAck);
		p.Put32(ownTag);
		p.Put32(Window);
		p.Put16(NumStreams);
		p.Put16(NumStreams);
		p.Put32(confirmed + 1);
		PutExtensions(p);
		// What it said is remembered here, so the cookie only shows that it has got this
		p.Put16(StateCookie);
		p.Put16(12);
		p.Put32(cookieSecret[0]);
		p.Put32(cookieSecret[1]);
		p.End();
		p.Send(events);
	}

	void Sctp::SendCookie() {
		Packet p(peerTag);
		p.Begin(CookieEcho);
		p.Put(cookie);
		p.End();
		p.Send(events);
	}

	void Sctp::ReadInit(const uint8_t *chunk, std::size_t size, bool isAck, uint64_t now) {
		if (size < 20)
			return;
		const uint32_t tag = Get32(chunk + 4);
		if (!tag || state == State::Closed)
			return;
		if (state == State::Open || state == State::Echoed) {
			// late, or its answer was lost
			if (!isAck && tag == peerTag)
				SendInitAck(tag);
			return;
		}
		peerTag = tag;
		peerWindow = Get32(chunk + 8);
		received = Get32(chunk + 16) - 1;
		std::string found;
		peerForwards = false;
		for (std::size_t at = 20; at + 4 <= size;) {
			const uint32_t type = Get16(chunk + at), length = Get16(chunk + at + 2);
			if (length < 4 || at + length > size)
				break;
			if (type == ForwardTsnSupported)
				peerForwards = true;
			if (type == StateCookie)
				found.assign(reinterpret_cast<const char *>(chunk) + at + 4, length - 4);
			at += (length + 3) & ~3U;
		}
		if (!isAck) {
			SendInitAck(tag);
			return;
		}
		if (found.empty())
			return;
		cookie = found;
		state = State::Echoed;
		timeouts = 0;
		timerAt = now + patience;
		SendCookie();
	}

	void Sctp::Establish(uint64_t now) {
		if (state == State::Open)
			return;
		state = State::Open;
		cookie.clear();
		timeouts = 0;
		timerAt = 0;
		events.open();
		if (state == State::Open)
			Flush(now);
	}

	void Sctp::Close(bool tell) {
		if (state == State::Closed)
			return;
		state = State::Closed;
		outgoing.clear();
		incoming.clear();
		if (tell)
			events.closed();
	}

	void Sctp::Abort() {
		if (peerTag && state != State::Closed) {
			Packet p(peerTag);
			p.Begin(AbortChunk);
			p.End();
			p.Send(events);
		}
		Close(false);
	}

	// --- receiving ------------------------------------------------------------------

	void Sctp::Receive(const uint8_t *data, std::size_t size, uint64_t now) {
		if (size < HeaderSize + 4 || state == State::Closed)
			return;
		uint32_t sum = 0;
		for (int i = 0; i < 4; i++)
			sum |= static_cast<uint32_t>(data[8 + i]) << (8 * i);
		if (sum != Checksum(data, size))
			return;
		const uint32_t tag = Get32(data + 4);
		const int first = data[HeaderSize];
		if (first == Init ? tag != 0 : tag != ownTag && !(first == AbortChunk && tag == peerTag))
			return;

		bool hasData = false;
		for (std::size_t at = HeaderSize; at + 4 <= size && state != State::Closed;) {
			const uint8_t *const chunk = data + at;
			const std::size_t length = Get16(chunk + 2);
			if (length < 4 || at + length > size)
				break;
			at += (length + 3) & ~static_cast<std::size_t>(3);
			switch (chunk[0]) {
				case Init: ReadInit(chunk, length, false, now); break;
				case InitAck: ReadInit(chunk, length, true, now); break;
				case CookieEcho:
					if (length < 12 || Get32(chunk + 4) != cookieSecret[0] ||
					    Get32(chunk + 8) != cookieSecret[1] || !peerTag)
						return;
					{
						Packet p(peerTag);
						p.Begin(CookieAck);
						p.End();
						p.Send(events);
					}
					Establish(now);
					break;
				case CookieAck:
					if (state == State::Echoed)
						Establish(now);
					break;
				case Data:
					if (state == State::Open) {
						ReadData(chunk, length);
						hasData = true;
					}
					break;
				case ForwardTsn:
					if (state == State::Open) {
						ReadForward(chunk, length);
						hasData = true;
					}
					break;
				case Sack:
					if (state == State::Open)
						ReadSack(chunk, length, now);
					break;
				case Heartbeat: {
					Packet p(peerTag);
					p.Begin(HeartbeatAck);
					p.Put(std::string(reinterpret_cast<const char *>(chunk) + 4, length - 4));
					p.End();
					p.Send(events);
				} break;
				case Shutdown: {
					Packet p(peerTag);
					p.Begin(ShutdownAck);
					p.End();
					p.Send(events);
					Close(true);
				} break;
				case AbortChunk:
				case ShutdownComplete: Close(true); break;
				default:
					// the highest bit says whether what follows is to be read
					if (!(chunk[0] & 0x80))
						return;
			}
		}
		if (hasData && state == State::Open) {
			AdvanceReceived();
			Deliver();
			if (state != State::Open)
				return;
			if (++unconfirmedPackets >= 2)
				sackNow = true;
			else if (!sackAt)
				sackAt = now + SackDelay;
			// what comes out of order may be a loss that the other side should know about
			const bool gap = !incoming.empty() && IsBefore(received, incoming.rbegin()->first);
			if (sackNow || gap)
				SendSack();
		}
	}

	void Sctp::ReadData(const uint8_t *chunk, std::size_t size) {
		if (size <= DataHeaderSize)
			return;
		const uint32_t tsn = Get32(chunk + 4);
		const std::size_t length = size - DataHeaderSize;
		if (!IsBefore(received, tsn) || incoming.count(tsn)) {
			sackNow = true; // it has not heard that this one is here
			return;
		}
		// Only what fills the gap at the front may take more memory than was offered.
		if (bufferedIn + length > Window && tsn != received + 1)
			return;
		if (tsn - received > 0x10000)
			return;
		Incoming in;
		in.flags = chunk[1];
		in.stream = static_cast<uint16_t>(Get16(chunk + 8));
		in.ssn = static_cast<uint16_t>(Get16(chunk + 10));
		in.kind = Get32(chunk + 12);
		in.data.assign(reinterpret_cast<const char *>(chunk) + DataHeaderSize, length);
		bufferedIn += length;
		incoming.emplace(tsn, std::move(in));
	}

	void Sctp::AdvanceReceived() {
		while (incoming.count(received + 1))
			received++;
	}

	void Sctp::Deliver() {
		// What is complete goes out. An ordered message waits for the one before it.
		for (auto it = incoming.begin(); it != incoming.end();) {
			const Incoming &first = it->second;
			const bool ordered = !(first.flags & Unordered);
			const bool known = first.stream < NumStreams;
			if (first.delivered || !(first.flags & Beginning) ||
			    (ordered && known && first.ssn != expectedSsn[first.stream])) {
				++it;
				continue;
			}
			auto last = it;
			uint32_t tsn = it->first;
			while (last != incoming.end() && last->first == tsn && !last->second.delivered &&
			       !(last->second.flags & Ending)) {
				++last;
				++tsn;
			}
			if (last == incoming.end() || last->first != tsn || last->second.delivered) {
				it = last == it ? std::next(it) : last;
				continue;
			}
			const int stream = first.stream;
			const uint32_t kind = first.kind;
			std::string message;
			for (auto end = std::next(last); it != end; ++it) {
				bufferedIn -= it->second.data.size();
				if (message.empty())
					message = std::move(it->second.data);
				else
					message += it->second.data;
				it->second.data = std::string();
				it->second.delivered = true;
			}
			if (ordered && known)
				expectedSsn[stream]++;
			if (known)
				events.message(stream, kind, message);
			if (state != State::Open)
				return;
			if (ordered)
				it = incoming.begin(); // the next one of this stream may be anywhere
		}
		for (auto it = incoming.begin(); it != incoming.end() && !IsBefore(received, it->first);)
			it = it->second.delivered ? incoming.erase(it) : std::next(it);
	}

	void Sctp::ReadForward(const uint8_t *chunk, std::size_t size) {
		if (size < 8)
			return;
		const uint32_t tsn = Get32(chunk + 4);
		sackNow = true;
		if (!IsBefore(received, tsn))
			return;
		received = tsn;
		AdvanceReceived();
		Deliver();
		if (state != State::Open)
			return;
		for (std::size_t at = 8; at + 4 <= size; at += 4) {
			const uint32_t stream = Get16(chunk + at);
			const uint16_t next = static_cast<uint16_t>(Get16(chunk + at + 2) + 1);
			if (stream < NumStreams && static_cast<int16_t>(next - expectedSsn[stream]) > 0)
				expectedSsn[stream] = next;
		}
		// the rest of these messages is not going to come
		for (auto it = incoming.begin(); it != incoming.end() && !IsBefore(tsn, it->first);) {
			const Incoming &in = it->second;
			const bool waits = !(in.flags & Unordered) && in.stream < NumStreams &&
			                   static_cast<int16_t>(in.ssn - expectedSsn[in.stream]) >= 0;
			if (waits) {
				++it;
				continue;
			}
			bufferedIn -= in.data.size();
			it = incoming.erase(it);
		}
	}

	void Sctp::SendSack() {
		sackNow = false;
		sackAt = 0;
		unconfirmedPackets = 0;
		Packet p(peerTag);
		p.Begin(Sack);
		p.Put32(received);
		p.Put32(bufferedIn < Window ? Window - bufferedIn : 0);
		std::vector<std::pair<uint16_t, uint16_t>> blocks;
		for (auto it = incoming.upper_bound(received); it != incoming.end(); ++it) {
			const uint16_t at = static_cast<uint16_t>(it->first - received);
			if (!blocks.empty() && blocks.back().second + 1 == at)
				blocks.back().second = at;
			else if (blocks.size() < 100)
				blocks.emplace_back(at, at);
			else
				break;
		}
		p.Put16(blocks.size());
		p.Put16(0);
		for (const auto &b : blocks) {
			p.Put16(b.first);
			p.Put16(b.second);
		}
		p.End();
		p.Send(events);
	}

	// --- sending --------------------------------------------------------------------

	bool Sctp::Send(int stream, uint32_t kind, const void *data, std::size_t size, bool ordered,
	                int retries, uint64_t now) {
		if (state != State::Open || stream < 0 || stream >= NumStreams || !size ||
		    GetBufferedAmount(-1) + size > MaxQueued)
			return false;
		const char *const bytes = static_cast<const char *>(data);
		constexpr std::size_t Largest = (MaxPacket - HeaderSize - DataHeaderSize) & ~3;
		for (std::size_t at = 0; at < size; at += Largest) {
			Outgoing out;
			out.tsn = nextTsn++;
			out.stream = static_cast<uint16_t>(stream);
			out.ssn = ordered ? nextSsn[stream] : 0;
			out.kind = kind;
			out.retries = peerForwards ? retries : -1;
			out.flags = (at == 0 ? Beginning : 0) | (at + Largest >= size ? Ending : 0) |
			            (ordered ? 0 : Unordered);
			out.data.assign(bytes + at, std::min(Largest, size - at));
			outgoing.push_back(std::move(out));
		}
		if (ordered)
			nextSsn[stream]++;
		Flush(now);
		return true;
	}

	std::size_t Sctp::GetBufferedAmount(int stream) const {
		std::size_t sum = 0;
		for (const Outgoing &out : outgoing)
			if (!out.acknowledged && !out.abandoned && (stream < 0 || out.stream == stream))
				sum += out.data.size();
		return sum;
	}

	std::size_t Sctp::GetInFlight() const {
		std::size_t sum = 0;
		for (const Outgoing &out : outgoing)
			if (out.IsInFlight())
				sum += out.data.size();
		return sum;
	}

	void Sctp::Flush(uint64_t now) {
		if (state != State::Open)
			return;
		Packet p(peerTag);
		std::size_t inFlight = GetInFlight();
		for (Outgoing &out : outgoing) {
			if (out.acknowledged || out.abandoned || (out.timesSent && !out.lost))
				continue;
			// one packet may always be on its way, or nobody would ever hear of a larger window
			if (inFlight && (inFlight + out.data.size() > congestionWindow ||
			                 inFlight + out.data.size() > peerWindow))
				break;
			if (!p.IsEmpty() && p.GetSize() + DataHeaderSize + out.data.size() > MaxPacket) {
				p.Send(events);
				p = Packet(peerTag);
			}
			p.Begin(Data, out.flags);
			p.Put32(out.tsn);
			p.Put16(out.stream);
			p.Put16(out.ssn);
			p.Put32(out.kind);
			p.Put(out.data);
			p.End();
			inFlight += out.data.size();
			out.lost = false;
			out.timesMissed = 0;
			out.timesSent++;
			out.sentAt = now;
			if (!timerAt)
				timerAt = now + patience;
		}
		if (!p.IsEmpty())
			p.Send(events);
	}

	void Sctp::Abandon(uint32_t tsn) {
		auto it = std::find_if(outgoing.begin(), outgoing.end(),
		                       [&](const Outgoing &o) { return o.tsn == tsn; });
		if (it == outgoing.end())
			return;
		// the whole message, as half of one is of no use
		while (!(it->flags & Beginning) && it != outgoing.begin())
			--it;
		for (; it != outgoing.end(); ++it) {
			it->abandoned = true;
			if (it->flags & Ending)
				break;
		}
	}

	void Sctp::Lose(Outgoing &out) {
		if (out.retries >= 0 && out.timesSent > out.retries)
			Abandon(out.tsn);
		else
			out.lost = true;
	}

	void Sctp::SendForward() {
		if (outgoing.empty() || !outgoing.front().abandoned)
			return;
		uint32_t tsn = confirmed;
		std::map<uint16_t, uint16_t> streams;
		for (const Outgoing &out : outgoing) {
			if (!out.abandoned && !out.acknowledged)
				break;
			tsn = out.tsn;
			if (!(out.flags & Unordered) && out.abandoned)
				streams[out.stream] = out.ssn;
		}
		Packet p(peerTag);
		p.Begin(ForwardTsn);
		p.Put32(tsn);
		for (const auto &s : streams) {
			p.Put16(s.first);
			p.Put16(s.second);
		}
		p.End();
		p.Send(events);
	}

	void Sctp::MeasureTrip(double ms) {
		if (smoothTrip == 0.) {
			smoothTrip = ms;
			tripVariation = ms / 2.;
		} else {
			tripVariation += (std::fabs(smoothTrip - ms) - tripVariation) / 4.;
			smoothTrip += (ms - smoothTrip) / 8.;
		}
		patience = static_cast<uint64_t>(std::min<double>(
		  MostPatience, std::max<double>(LeastPatience, smoothTrip + 4. * tripVariation)));
	}

	void Sctp::ReadSack(const uint8_t *chunk, std::size_t size, uint64_t now) {
		if (size < 16)
			return;
		const uint32_t tsn = Get32(chunk + 4);
		const std::size_t numBlocks = Get16(chunk + 12);
		if (IsBefore(tsn, confirmed) || !IsBefore(tsn, nextTsn) || 16 + numBlocks * 4 > size)
			return;
		const std::size_t before = GetInFlight();
		std::size_t newly = 0;
		uint32_t highest = tsn;
		bool measured = false;
		auto confirm = [&](Outgoing &out) {
			if (out.acknowledged)
				return;
			if (!out.abandoned)
				newly += out.data.size();
			if (out.timesSent == 1 && !measured) {
				MeasureTrip(static_cast<double>(now - out.sentAt));
				measured = true;
			}
			out.acknowledged = true;
			out.lost = false;
			if (IsBefore(highest, out.tsn))
				highest = out.tsn;
		};
		const bool forward = tsn != confirmed;
		while (!outgoing.empty() && !IsBefore(tsn, outgoing.front().tsn)) {
			confirm(outgoing.front());
			outgoing.pop_front();
		}
		confirmed = tsn;
		for (std::size_t i = 0; i < numBlocks; i++) {
			const uint32_t from = tsn + Get16(chunk + 16 + i * 4),
			               to = tsn + Get16(chunk + 18 + i * 4);
			for (Outgoing &out : outgoing)
				if (!IsBefore(out.tsn, from) && !IsBefore(to, out.tsn) && out.timesSent)
					confirm(out);
		}
		peerWindow = Get32(chunk + 8);

		if (recovering && !IsBefore(confirmed, recoverUntil))
			recovering = false;
		// three later ones have arrived, so this one has not
		bool lost = false;
		if (newly)
			for (std::size_t i = 0; i < outgoing.size(); i++) {
				Outgoing &out = outgoing[i];
				if (!IsBefore(out.tsn, highest))
					break;
				if (out.IsInFlight() && ++out.timesMissed == 3) {
					Lose(out);
					lost = true;
				}
			}
		if (lost && !recovering) {
			slowStart = std::max<std::size_t>(congestionWindow / 2, 4 * MaxPacket);
			congestionWindow = slowStart;
			partlyConfirmed = 0;
			recovering = true;
			recoverUntil = nextTsn - 1;
		} else if (forward && !recovering && before + MaxPacket > congestionWindow) {
			if (congestionWindow <= slowStart) {
				congestionWindow += std::min<std::size_t>(newly, MaxPacket);
			} else if ((partlyConfirmed += newly) >= congestionWindow) {
				partlyConfirmed -= congestionWindow;
				congestionWindow += MaxPacket;
			}
		}

		if (forward)
			timeouts = 0;
		if (outgoing.empty())
			timerAt = 0;
		else if (forward)
			timerAt = now + patience;
		if (!outgoing.empty() && outgoing.front().abandoned && (forward || lost))
			SendForward();
		Flush(now);
	}

	void Sctp::Update(uint64_t now) {
		if (state == State::Closed)
			return;
		if (sackAt && now >= sackAt && state == State::Open)
			SendSack();
		if (!timerAt || now < timerAt)
			return;
		if (++timeouts > MaxTimeouts) {
			Close(true);
			return;
		}
		if (state == State::Waiting) {
			SendInit();
		} else if (state == State::Echoed) {
			SendCookie();
		} else {
			if (outgoing.empty() ||
			    (!outgoing.front().timesSent && !outgoing.front().abandoned)) {
				timerAt = 0;
				timeouts = 0;
				Flush(now);
				return;
			}
			slowStart = std::max<std::size_t>(congestionWindow / 2, 4 * MaxPacket);
			congestionWindow = MaxPacket;
			partlyConfirmed = 0;
			recovering = false;
			for (Outgoing &out : outgoing)
				if (out.IsInFlight())
					Lose(out);
			SendForward();
			timerAt = 0;
			Flush(now);
		}
		patience = std::min<uint64_t>(patience * 2, MostPatience);
		timerAt = now + patience;
	}
} // namespace webrtc
