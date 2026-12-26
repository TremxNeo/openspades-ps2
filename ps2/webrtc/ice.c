/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE. */
#include "ice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* of libjuice */
#include "agent.h"
#include "conn.h"
#include "random.h"
#include "timestamp.h"

#include "system.h"

typedef struct conn_impl {
	int socket;
	uint16_t port;
	uint32_t bound;
	timestamp_t next;
} conn_impl_t;

int conn_create(juice_agent_t *agent, udp_socket_config_t *config) {
	conn_impl_t *const c = calloc(1, sizeof(*c));
	struct sockaddr_in in;
	socklen_t size = sizeof(in);
	if (!c)
		return -1;
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	if (config->bind_address)
		in.sin_addr.s_addr = inet_addr(config->bind_address);
	c->socket = webrtc_open_socket(0);
	if (c->socket < 0) {
		free(c);
		return -1;
	}
	if (bind(c->socket, (struct sockaddr *)&in, sizeof(in)) ||
	    getsockname(c->socket, (struct sockaddr *)&in, &size)) {
		webrtc_close_socket(c->socket);
		free(c);
		return -1;
	}
	c->port = in.sin_port;
	c->bound = in.sin_addr.s_addr;
	c->next = current_timestamp();
	webrtc_lock();
	agent->conn_impl = c;
	webrtc_unlock();
	return 0;
}

void conn_destroy(juice_agent_t *agent) {
	conn_impl_t *const c = agent->conn_impl;
	webrtc_lock();
	agent->conn_impl = NULL;
	webrtc_unlock();
	webrtc_close_socket(c->socket);
	free(c);
}

void conn_lock(juice_agent_t *agent) {
	(void)agent;
	webrtc_lock();
}
void conn_unlock(juice_agent_t *agent) {
	(void)agent;
	webrtc_unlock();
}

int conn_interrupt(juice_agent_t *agent) {
	webrtc_lock();
	if (agent->conn_impl)
		((conn_impl_t *)agent->conn_impl)->next = current_timestamp();
	webrtc_unlock();
	return 0;
}

int conn_send(juice_agent_t *agent, const addr_record_t *to, const char *data, size_t size,
              int ds) {
	const conn_impl_t *const c = agent->conn_impl;
	(void)ds;
	if (!c || to->addr.ss_family != AF_INET)
		return -1;
	return (int)sendto(c->socket, data, size, 0, (const struct sockaddr *)&to->addr, to->len);
}

void conn_tcp_connect(juice_agent_t *agent, const addr_record_t *to) {
	(void)agent;
	(void)to;
}

int conn_get_addrs(juice_agent_t *agent, addr_record_t *records, size_t count) {
	const conn_impl_t *const c = agent->conn_impl;
	struct sockaddr_in in;
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	in.sin_port = c->port;
	in.sin_addr.s_addr = c->bound ? c->bound : webrtc_own_address();
	if (!in.sin_addr.s_addr || !count)
		return 0;
	memset(records, 0, sizeof(*records));
	memcpy(&records->addr, &in, sizeof(in));
	records->len = sizeof(in);
	records->socktype = SOCK_DGRAM;
	return 1;
}

int webrtc_ice_socket(juice_agent_t *agent) {
	const conn_impl_t *const c = agent->conn_impl;
	return c ? c->socket : -1;
}

void webrtc_ice_update(juice_agent_t *agent) {
	static char buffer[2048];
	conn_impl_t *const c = agent->conn_impl;
	int i, any = 0;
	if (!c)
		return;
	/* not for ever, as others wait as well */
	for (i = 0; i < 32; i++) {
		addr_record_t from;
		int size;
		memset(&from, 0, sizeof(from));
		from.len = sizeof(from.addr);
		from.socktype = SOCK_DGRAM;
		size = (int)recvfrom(c->socket, buffer, sizeof(buffer), 0, (struct sockaddr *)&from.addr,
		                     &from.len);
		/* An error is about an earlier packet that did not arrive. ICE finds that out itself. */
		if (size <= 0)
			break;
		any = 1;
		if (agent_conn_recv(agent, buffer, (size_t)size, &from))
			break;
	}
	if (any || c->next <= current_timestamp())
		if (agent_conn_update(agent, &c->next))
			c->next = current_timestamp() + 1000;
}

/* --- instead of `timestamp.c` and `random.c` ------------------------------------------- */

timestamp_t current_timestamp(void) { return (timestamp_t)webrtc_now(); }

void juice_random(void *out, size_t size) { webrtc_random(out, size); }
void juice_random_str64(char *out, size_t size) {
	static const char Letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t i;
	if (!size)
		return;
	webrtc_random(out, size);
	for (i = 0; i + 1 < size; i++)
		out[i] = Letters[(unsigned char)out[i] & 63];
	out[size - 1] = 0;
}
uint32_t juice_rand32(void) {
	uint32_t r;
	webrtc_random(&r, sizeof(r));
	return r;
}
uint64_t juice_rand64(void) {
	uint64_t r;
	webrtc_random(&r, sizeof(r));
	return r;
}

/* --- names, instead of what lwIP has: that can take half a minute ----------------------- */

struct found {
	struct addrinfo info;
	struct sockaddr_in address;
};

static int is_numeric(const char *name) {
	int dots = 0, digits = 0;
	for (; *name; name++) {
		if (*name == '.') {
			if (!digits)
				return 0;
			dots++;
			digits = 0;
		} else if (*name < '0' || *name > '9' || ++digits > 3) {
			return 0;
		}
	}
	return dots == 3 && digits;
}

int webrtc_getaddrinfo(const char *name, const char *service, const struct addrinfo *hints,
                       struct addrinfo **out) {
	uint32_t address;
	struct found *f;
	*out = NULL;
	if (!name)
		return EAI_NONAME;
	if (is_numeric(name))
		address = inet_addr(name);
	else if ((hints->ai_flags & AI_NUMERICHOST) || strchr(name, ':') ||
	         !webrtc_resolve(name, &address))
		return EAI_NONAME;
	f = calloc(1, sizeof(*f));
	if (!f)
		return EAI_MEMORY;
	f->address.sin_family = AF_INET;
	f->address.sin_port = htons((uint16_t)(service ? atoi(service) : 0));
	f->address.sin_addr.s_addr = address;
	f->info.ai_family = AF_INET;
	f->info.ai_socktype = hints->ai_socktype;
	f->info.ai_protocol = hints->ai_protocol;
	f->info.ai_addr = (struct sockaddr *)&f->address;
	f->info.ai_addrlen = sizeof(f->address);
	*out = &f->info;
	return 0;
}
void webrtc_freeaddrinfo(struct addrinfo *info) { free(info); }

int webrtc_getnameinfo(const struct sockaddr *address, socklen_t size, char *host,
                       socklen_t host_size, char *service, socklen_t service_size, int flags) {
	const struct sockaddr_in *const in = (const struct sockaddr_in *)address;
	unsigned char b[4];
	(void)size;
	(void)flags;
	if (address->sa_family != AF_INET)
		return EAI_FAIL;
	memcpy(b, &in->sin_addr, 4);
	if (host)
		snprintf(host, host_size, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]);
	if (service)
		snprintf(service, service_size, "%d", ntohs(in->sin_port));
	return 0;
}
