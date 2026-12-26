// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Two ends of the SCTP for WebRTC's data channels, with a bad network in between.

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../webrtc/room.h"
#include "../webrtc/sctp.h"

void Check(bool ok, const char *what);

namespace {
	using webrtc::Sctp;

	struct Link {
		std::mt19937 random;
		/** Of 100 packets. */
		int lost, late, twice;
		uint64_t now = 1000;
		std::multimap<uint64_t, std::function<void()>> onTheWay;
		int numPackets = 0;

		Link(int seed, int lost, int late, int twice)
		    : random(seed), lost(lost), late(late), twice(twice) {}
		int Roll(int sides) { return static_cast<int>(random() % sides); }
		void Carry(std::function<void()> arrive) {
			numPackets++;
			if (Roll(100) < lost)
				return;
			const uint64_t at = now + 20 + (Roll(100) < late ? Roll(60) : 0);
			onTheWay.emplace(at, arrive);
			if (Roll(100) < twice)
				onTheWay.emplace(at + Roll(30), arrive);
		}
	};

	struct End {
		std::unique_ptr<Sctp> sctp;
		std::vector<std::string> ordered, others;
		bool open = false, closed = false;

		End(Link &link, End *&other) {
			Sctp::Events e;
			e.send = [&link, &other](const uint8_t *data, std::size_t size) {
				const std::string packet(reinterpret_cast<const char *>(data), size);
				link.Carry([&link, &other, packet] {
					other->sctp->Receive(reinterpret_cast<const uint8_t *>(packet.data()),
					                     packet.size(), link.now);
				});
			};
			e.message = [this](int stream, uint32_t kind, const std::string &m) {
				(stream == 0 && kind == 53 ? ordered : others).push_back(m);
			};
			e.open = [this] { open = true; };
			e.closed = [this] { closed = true; };
			sctp.reset(new Sctp(e, [&link] { return static_cast<uint32_t>(link.random()); }));
		}
	};

	bool Exchange(int seed, int lost, int late, int twice, bool both, int &unreliable) {
		Link link(seed, lost, late, twice);
		End *pa, *pb;
		End a(link, pb), b(link, pa);
		pa = &a;
		pb = &b;
		std::vector<std::string> fromA, fromB;
		auto text = [&](int size) {
			std::string s(size, 0);
			for (char &c : s)
				c = static_cast<char>(link.random());
			return s;
		};
		a.sctp->Connect(link.now);
		// an end that never connects still answers one that does
		if (both)
			link.onTheWay.emplace(link.now + link.Roll(60), [&] { b.sctp->Connect(link.now); });
		else
			b.sctp->Connect(link.now);
		int sent = 0;
		const uint64_t end = link.now + 120000;
		for (; link.now < end; link.now++) {
			while (!link.onTheWay.empty() && link.onTheWay.begin()->first <= link.now) {
				const auto arrive = link.onTheWay.begin()->second;
				link.onTheWay.erase(link.onTheWay.begin());
				arrive();
			}
			a.sctp->Update(link.now);
			b.sctp->Update(link.now);
			if (!a.open || !b.open)
				continue;
			// one side sends something like a map, the other one little and often
			if (fromA.size() < 150) {
				const std::string m = text(1 + link.Roll(8192));
				if (a.sctp->Send(0, 53, m.data(), m.size(), true, -1, link.now))
					fromA.push_back(m);
			}
			if (link.now % 33 == 0 && sent < 600) {
				const std::string m = text(1 + link.Roll(30));
				if (b.sctp->Send(0, 53, m.data(), m.size(), true, -1, link.now))
					fromB.push_back(m);
				const std::string number = std::to_string(sent++);
				b.sctp->Send(1, 53, number.data(), number.size(), false, 0, link.now);
			}
			if (sent == 600 && b.ordered.size() == fromA.size() &&
			    a.ordered.size() == fromB.size() && !a.sctp->GetBufferedAmount(-1) &&
			    !b.sctp->GetBufferedAmount(-1))
				break;
		}
		unreliable = static_cast<int>(a.others.size());
		std::map<std::string, int> seen;
		bool once = true;
		for (const std::string &m : a.others)
			once = once && ++seen[m] == 1;
		return b.ordered == fromA && a.ordered == fromB && once && !a.closed && !b.closed &&
		       fromA.size() == 150 && sent == 600;
	}
} // namespace

void CheckWebRtc() {
	int unreliable = 0;
	Check(Exchange(1, 0, 0, 0, false, unreliable) && unreliable == 600,
	      "messages cross a good network");
	bool all = true;
	int most = 0;
	for (int seed = 2; seed < 42; seed++) {
		all = Exchange(seed, seed % 4 * 5, seed % 5 * 10, seed % 3 * 5, seed & 1, unreliable) && all;
		if (seed % 4 == 3)
			most = std::max(most, unreliable);
	}
	Check(all, "and a bad one, all of them, once and in order");
	Check(most < 600 && most > 400, "except those that need not arrive");

	std::mt19937 random(7);
	Link link(8, 0, 0, 0);
	End *pa, *pb;
	End a(link, pb), b(link, pa);
	pa = &a;
	pb = &b;
	a.sctp->Connect(link.now);
	b.sctp->Connect(link.now);
	auto pass = [&](int milliseconds) {
		for (const uint64_t end = link.now + milliseconds; link.now < end; link.now++) {
			while (!link.onTheWay.empty() && link.onTheWay.begin()->first <= link.now) {
				const auto arrive = link.onTheWay.begin()->second;
				link.onTheWay.erase(link.onTheWay.begin());
				arrive();
			}
			a.sctp->Update(link.now);
			b.sctp->Update(link.now);
		}
	};
	pass(500);
	for (int i = 0; i < 20000; i++) {
		uint8_t junk[64];
		for (uint8_t &c : junk)
			c = static_cast<uint8_t>(random());
		a.sctp->Receive(junk, random() % sizeof(junk), link.now);
	}
	a.sctp->Send(0, 53, "still here", 10, true, -1, link.now);
	pass(500);
	Check(b.ordered.size() == 1 && b.ordered[0] == "still here", "nonsense changes nothing");
	b.sctp->Abort();
	pass(500);
	Check(a.closed && !b.closed, "the other side hears of the end");
	link.lost = 100;
	End c(link, pb);
	c.sctp->Connect(link.now);
	for (int i = 0; i < 60000 && !c.closed; i++)
		c.sctp->Update(link.now++);
	Check(c.closed, "and nobody waits for ever");

	Check(ps2::ReadRoomCode("hk4m-7trw") == "room:HK4M7TRW" &&
	        ps2::ReadRoomCode("HK4M7TRW my secret") == "room:HK4M7TRW my secret",
	      "a code can be typed in several ways");
	Check(ps2::ReadRoomCode("aos://1677721:32887").empty() && ps2::ReadRoomCode("77777777").empty() &&
	        ps2::ReadRoomCode("example.com").empty() && ps2::ReadRoomCode("").empty(),
	      "and no address looks like one");
}
