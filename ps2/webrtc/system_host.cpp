// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "system.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <random>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

uint64_t webrtc_now() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
	         std::chrono::steady_clock::now().time_since_epoch())
	  .count();
}
long long webrtc_time(long long *out) {
	const long long now = std::time(nullptr);
	if (out)
		*out = now;
	return now;
}
void webrtc_find_time() {}
void webrtc_random(void *out, size_t size) {
	std::random_device device;
	for (size_t i = 0; i < size; i++)
		static_cast<unsigned char *>(out)[i] = static_cast<unsigned char>(device());
}

void webrtc_stir(const void *, size_t) {}

int webrtc_resolve(const char *name, uint32_t *address) {
	addrinfo hints = {}, *found = nullptr;
	hints.ai_family = AF_INET;
	if (getaddrinfo(name, nullptr, &hints, &found) || !found)
		return 0;
	*address = reinterpret_cast<const sockaddr_in *>(found->ai_addr)->sin_addr.s_addr;
	freeaddrinfo(found);
	return 1;
}
uint32_t webrtc_own_address() {
	// nothing is sent, but this finds out where it would leave
	const int s = socket(AF_INET, SOCK_DGRAM, 0);
	sockaddr_in in = {};
	in.sin_family = AF_INET;
	in.sin_port = htons(9);
	in.sin_addr.s_addr = inet_addr("192.0.2.1");
	socklen_t size = sizeof(in);
	const bool ok = !connect(s, reinterpret_cast<sockaddr *>(&in), sizeof(in)) &&
	                !getsockname(s, reinterpret_cast<sockaddr *>(&in), &size);
	close(s);
	return ok ? in.sin_addr.s_addr : inet_addr("127.0.0.1");
}

int webrtc_open_socket(int stream) {
	const int s = socket(AF_INET, stream ? SOCK_STREAM : SOCK_DGRAM, 0);
	if (s >= 0)
		fcntl(s, F_SETFL, O_NONBLOCK);
	return s;
}
void webrtc_close_socket(int s) { close(s); }
int webrtc_would_wait() { return errno == EAGAIN || errno == EWOULDBLOCK; }

int webrtc_pthread_create(pthread_t *thread, const pthread_attr_t *attributes,
                          void *(*run)(void *), void *argument) {
	return pthread_create(thread, attributes, run, argument);
}
void webrtc_put_packets_first(int) {}
