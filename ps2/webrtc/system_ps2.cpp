// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "system.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <arpa/inet.h>
#include <delaythread.h>
#include <kernel.h>
#include <timer.h>
#include <unistd.h>
extern "C" {
#include <ps2ip.h>
#include <ps2sdkapi.h>
}

#include <mbedtls/sha256.h>

#include "../src/network.h"

namespace {
	/** Those of the game and of lwIP are 0x70 and 0x58. The lower ones come first. */
	enum { WorkPriority = 0x60, PacketPriority = 0x30, StackSize = 64 * 1024 };

	class Interrupts {
		const int were = DIntr();

	public:
		~Interrupts() {
			if (were)
				EIntr();
		}
	};

	uint32_t GetCycles() {
		uint32_t cycles;
		asm volatile("mfc0 %0, $9" : "=r"(cycles));
		return cycles;
	}

	bool GetConfig(t_ip_info &info) {
		return ps2ip_getconfig(const_cast<char *>("sm0"), &info) > 0;
	}

	/** Seconds between the start of the console and 1970, once somebody has said the time. */
	volatile long long startedAt = 0;

	/** Asks a time server (RFC 4330). */
	bool AskTime(uint32_t address) {
		const int s = webrtc_open_socket(0);
		if (s < 0)
			return false;
		sockaddr_in to = {};
		to.sin_family = AF_INET;
		to.sin_port = htons(123);
		to.sin_addr.s_addr = address;
		unsigned char packet[48] = {0x23};
		// it sends these back, so that nobody else can answer
		webrtc_random(packet + 40, 8);
		unsigned char mine[8];
		std::memcpy(mine, packet + 40, 8);
		bool found = false;
		sendto(s, packet, sizeof(packet), 0, reinterpret_cast<sockaddr *>(&to), sizeof(to));
		for (int i = 0; i < 100 && !found; i++) {
			DelayThread(10000);
			sockaddr_in from = {};
			socklen_t size = sizeof(from);
			if (recvfrom(s, packet, sizeof(packet), 0, reinterpret_cast<sockaddr *>(&from), &size) !=
			      static_cast<int>(sizeof(packet)) ||
			    from.sin_addr.s_addr != address || (packet[0] & 7) != 4 || !packet[1] ||
			    std::memcmp(packet + 24, mine, 8))
				continue;
			const uint32_t since1900 =
			  packet[40] << 24 | packet[41] << 16 | packet[42] << 8 | packet[43];
			// this begins again in 2036
			long long now = static_cast<long long>(since1900) - 2208988800LL;
			if (now < 0)
				now += 1LL << 32;
			startedAt = now - static_cast<long long>(webrtc_now() / 1000);
			webrtc_stir(packet, sizeof(packet));
			found = true;
		}
		webrtc_close_socket(s);
		return found;
	}
} // namespace

uint64_t webrtc_now() { return GetTimerSystemTime() / (kBUSCLK / 1000); }

long long webrtc_time(long long *out) {
	const long long now = startedAt ? startedAt + static_cast<long long>(webrtc_now() / 1000)
	                                : static_cast<long long>(std::time(nullptr));
	if (out)
		*out = now;
	return now;
}

void webrtc_find_time() {
	for (const char *name : {"time.google.com", "pool.ntp.org"}) {
		uint32_t address;
		if (startedAt || (webrtc_resolve(name, &address) && AskTime(address)))
			return;
	}
}

// --- random numbers ---------------------------------------------------------------------------
//
// The console has nothing that makes them. What is hard to know from outside is when exactly
// things happen: the processor counts 295 million times a second, and nobody else sees what it
// has counted to when a button is pressed or a packet arrives. All of that goes into one pool.
// This is as good as it gets here, but no match for the source that a newer machine has.

namespace {
	unsigned char pool[32];
	uint32_t numDraws = 0;

	/** pool = SHA-256(pool, cycles, data) */
	void Mix(const void *data, size_t size) {
		mbedtls_sha256_context c;
		mbedtls_sha256_init(&c);
		mbedtls_sha256_starts(&c, 0);
		mbedtls_sha256_update(&c, pool, sizeof(pool));
		const uint32_t cycles = GetCycles();
		mbedtls_sha256_update(&c, reinterpret_cast<const unsigned char *>(&cycles), sizeof(cycles));
		mbedtls_sha256_update(&c, static_cast<const unsigned char *>(data), size);
		mbedtls_sha256_finish(&c, pool);
		mbedtls_sha256_free(&c);
	}
} // namespace

void webrtc_stir(const void *data, size_t size) {
	const Interrupts none;
	Mix(data, size);
}

void webrtc_random(void *out, size_t size) {
	unsigned char *to = static_cast<unsigned char *>(out);
	while (size) {
		unsigned char block[33], hash[32];
		{
			const Interrupts none;
			Mix(&++numDraws, sizeof(numDraws));
			std::memcpy(block, pool, sizeof(pool));
		}
		// not the pool itself, which has to stay a secret
		block[32] = 1;
		mbedtls_sha256(block, sizeof(block), hash, 0);
		const size_t part = size < sizeof(hash) ? size : sizeof(hash);
		std::memcpy(to, hash, part);
		to += part;
		size -= part;
	}
}

// --- the network ------------------------------------------------------------------------------

int webrtc_resolve(const char *name, uint32_t *address) {
	struct Control : ps2::JobControl {
		bool IsCanceled() const override { return false; }
	} control;
	// as in `Ps2Network::FindNameServers`
	ps2::Ip4 servers[5];
	int numServers = 0;
	for (int i = 0; i < 2; i++)
		if (const ps2::Ip4 a = ip4_addr_get_u32(ip_2_ip4(dns_getserver(i))))
			servers[numServers++] = a;
	t_ip_info info;
	if (GetConfig(info) && info.gw.s_addr)
		servers[numServers++] = info.gw.s_addr;
	const int numOwn = numServers;
	for (const char *open : {"1.1.1.1", "8.8.8.8"})
		ps2::ParseIp4(open, servers[numServers++]);
	ps2::Ip4 found = 0;
	if (!ps2::ResolveName(control, name, servers, numServers, numOwn, found))
		return 0;
	*address = found;
	webrtc_stir(&found, sizeof(found));
	return 1;
}

uint32_t webrtc_own_address() {
	t_ip_info info;
	return GetConfig(info) ? info.ipaddr.s_addr : 0;
}

int webrtc_open_socket(int stream) {
	const int s = socket(AF_INET, stream ? SOCK_STREAM : SOCK_DGRAM, 0);
	int yes = 1;
	// see `Socket` in network.cpp
	if (s >= 0 && _ps2sdk_ioctl(s, FIONBIO, &yes) < 0) {
		close(s);
		return -1;
	}
	return s;
}
void webrtc_close_socket(int s) { close(s); }
int webrtc_would_wait() { return errno == EAGAIN || errno == EWOULDBLOCK; }

int inet_pton(int family, const char *text, void *out) {
	ps2::Ip4 address;
	if (family != AF_INET || !ps2::ParseIp4(text, address))
		return 0;
	std::memcpy(out, &address, 4);
	return 1;
}
const char *inet_ntop(int family, const void *address, char *out, socklen_t size) {
	unsigned char b[4];
	if (family != AF_INET)
		return nullptr;
	std::memcpy(b, address, 4);
	const int length = std::snprintf(out, size, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]);
	return length < static_cast<int>(size) ? out : nullptr;
}

// --- threads ----------------------------------------------------------------------------------

namespace {
	struct Start {
		void *(*run)(void *);
		void *argument;
	};
	void *Run(void *p) {
		const Start start = *static_cast<Start *>(p);
		std::free(p);
		ChangeThreadPriority(GetThreadId(), WorkPriority);
		return start.run(start.argument);
	}
} // namespace

int webrtc_pthread_create(pthread_t *thread, const pthread_attr_t *, void *(*run)(void *),
                          void *argument) {
	Start *const start = static_cast<Start *>(std::malloc(sizeof(Start)));
	if (!start)
		return EAGAIN;
	*start = {run, argument};
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	pthread_attr_setstacksize(&attributes, StackSize);
	const int error = pthread_create(thread, &attributes, Run, start);
	pthread_attr_destroy(&attributes);
	if (error)
		std::free(start);
	return error;
}

void webrtc_put_packets_first(int yes) {
	ChangeThreadPriority(GetThreadId(), yes ? PacketPriority : WorkPriority);
}
