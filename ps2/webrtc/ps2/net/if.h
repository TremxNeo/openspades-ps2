/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../../LICENSE.
 *
 * What libjuice expects of a system. PS2SDK's lwIP only knows IPv4. */
#pragma once

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>

struct sockaddr_in6 {
	u8 sin6_len;
	sa_family_t sin6_family;
	in_port_t sin6_port;
	u32 sin6_flowinfo;
	struct in6_addr sin6_addr;
	u32 sin6_scope_id;
};

/* PS2SDK's has just enough room for IPv4. libjuice writes IPv6 addresses into it, too, also
 * those that somebody else has sent. */
struct webrtc_sockaddr_storage {
	u8 s2_len;
	sa_family_t ss_family;
	u8 rest[sizeof(struct sockaddr_in6) - 2];
} __attribute__((aligned(8)));
#define sockaddr_storage webrtc_sockaddr_storage

#define NI_NUMERICHOST 1
#define NI_NUMERICSERV 2
#define NI_DGRAM 4
int getnameinfo(const struct sockaddr *address, socklen_t size, char *host, socklen_t host_size,
                char *service, socklen_t service_size, int flags);
