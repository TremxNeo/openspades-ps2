/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
 *
 * What `ENet/unix.c` does on a PC, for lwIP on the PS2's main processor.
 *
 * lwIP keeps no more than two datagrams for the sockets, and the game looks for new
 * ones no more than 60 times a second. While a server sends its map, that would lose
 * most of it. So a thread collects them. It comes before the one that brings lwIP
 * what the network adapter has received, so it takes each datagram as it comes.
 */

#include <stdio.h>
#include <string.h>

#include <delaythread.h>
#include <kernel.h>
#include <timer.h>

#include <netdb.h>
#include <ps2ip.h>

#include <enet/enet.h>

/* A datagram is never larger than what Ethernet can carry in one piece. */
enum { NumSlots = 128, SlotSize = 1472, ThreadPriority = 0x30 };

typedef struct {
	struct sockaddr_in from;
	int length;
	enet_uint8 data[SlotSize];
} Slot;

static Slot slots[NumSlots];
/* The thread only changes `written`, and the game only changes `taken`. */
static volatile unsigned int written, taken;
static volatile int receiving = ENET_SOCKET_NULL;
/* The last time that a server has sent, when it came, and how many there were. */
static volatile unsigned int numTimes;
static unsigned int connection;
static enet_uint16 serverTime;
static enet_uint32 ownTime;
/* whether the thread sleeps until there is a free slot */
static volatile int full = 0;
static int thread = -1;
static unsigned char stack[0x4000] __attribute__((aligned(16)));
extern void *_gp;

static enet_uint32 Milliseconds(void) {
	return (enet_uint32)(GetTimerSystemTime() / (kBUSCLK / 1000));
}

static void Receive(void *argument) {
	const int socket = receiving;
	(void)argument;
	for (;;) {
		/* While all slots are full, the oldest datagram in lwIP waits as well. */
		if (written - taken == NumSlots) {
			full = 1;
			SleepThread();
			continue;
		}
		Slot *const slot = &slots[written % NumSlots];
		socklen_t size = sizeof(slot->from);
		slot->length =
		  recvfrom(socket, slot->data, SlotSize, 0, (struct sockaddr *)&slot->from, &size);
		if (slot->length < 0) {
			DelayThread(10000);
			continue;
		}
		/* as in `ENetProtocolHeader` */
		if (slot->length >= 4 && (slot->data[0] & (ENET_PROTOCOL_HEADER_FLAG_SENT_TIME >> 8))) {
			serverTime = (enet_uint16)(slot->data[2] << 8 | slot->data[3]);
			ownTime = Milliseconds();
			numTimes++;
		}
		asm volatile("" ::: "memory");
		written++;
	}
}

static void StopReceiving(void) {
	receiving = ENET_SOCKET_NULL;
	/* The game only runs while the thread waits, so it holds nothing. lwIP has no
	 * time-outs here with which it could end by itself. */
	if (thread >= 0) {
		TerminateThread(thread);
		DeleteThread(thread);
	}
	thread = -1;
}

/* For `Pace`. False if there is nothing new. The thread can come in between. */
int Ps2TakeServerTime(unsigned int *whose, enet_uint16 *server, enet_uint32 *own) {
	static unsigned int seen = 0;
	unsigned int before;
	if (seen == numTimes)
		return 0;
	do {
		before = numTimes;
		asm volatile("" ::: "memory");
		*whose = connection;
		*server = serverTime;
		*own = ownTime;
		asm volatile("" ::: "memory");
	} while (before != numTimes);
	seen = before;
	return 1;
}

int enet_initialize(void) { return 0; }
void enet_deinitialize(void) {}

static enet_uint32 timeBase = 0;

enet_uint32 enet_host_random_seed(void) {
	return (enet_uint32)GetTimerSystemTime() * 2654435761U;
}
enet_uint32 enet_time_get(void) { return Milliseconds() - timeBase; }
void enet_time_set(enet_uint32 newTimeBase) { timeBase = Milliseconds() - newTimeBase; }

int enet_address_set_host_ip(ENetAddress *address, const char *name) {
	unsigned int part[4], i;
	char rest;
	enet_uint8 bytes[4];
	if (sscanf(name, "%u.%u.%u.%u%c", &part[0], &part[1], &part[2], &part[3], &rest) != 4)
		return -1;
	for (i = 0; i < 4; i++) {
		if (part[i] > 255)
			return -1;
		bytes[i] = (enet_uint8)part[i];
	}
	memcpy(&address->host, bytes, 4);
	return 0;
}

int enet_address_set_host(ENetAddress *address, const char *name) {
	struct hostent *entry;
	if (enet_address_set_host_ip(address, name) == 0)
		return 0;
	entry = gethostbyname(name);
	if (!entry || entry->h_addrtype != AF_INET || !entry->h_addr_list[0])
		return -1;
	memcpy(&address->host, entry->h_addr_list[0], 4);
	return 0;
}

int enet_address_get_host_ip(const ENetAddress *address, char *name, size_t nameLength) {
	enet_uint8 b[4];
	memcpy(b, &address->host, 4);
	return snprintf(name, nameLength, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]) < (int)nameLength
	         ? 0
	         : -1;
}
int enet_address_get_host(const ENetAddress *address, char *name, size_t nameLength) {
	return enet_address_get_host_ip(address, name, nameLength);
}

static void ToSocketAddress(const ENetAddress *address, struct sockaddr_in *out) {
	memset(out, 0, sizeof(*out));
	out->sin_family = AF_INET;
	out->sin_port = ENET_HOST_TO_NET_16(address->port);
	out->sin_addr.s_addr = address->host;
}

int enet_socket_bind(ENetSocket socket, const ENetAddress *address) {
	struct sockaddr_in in;
	ENetAddress any;
	any.host = ENET_HOST_ANY;
	any.port = 0;
	ToSocketAddress(address ? address : &any, &in);
	return bind(socket, (struct sockaddr *)&in, sizeof(in));
}

int enet_socket_get_address(ENetSocket socket, ENetAddress *address) {
	struct sockaddr_in in;
	socklen_t size = sizeof(in);
	if (getsockname(socket, (struct sockaddr *)&in, &size) < 0)
		return -1;
	address->host = in.sin_addr.s_addr;
	address->port = ENET_NET_TO_HOST_16(in.sin_port);
	return 0;
}

ENetSocket enet_socket_create(ENetSocketType type) {
	return type == ENET_SOCKET_TYPE_DATAGRAM ? socket(AF_INET, SOCK_DGRAM, 0) : ENET_SOCKET_NULL;
}

/* None of ENet's options matter here: only the thread waits in lwIP. */
int enet_socket_set_option(ENetSocket socket, ENetSocketOption option, int value) {
	(void)socket;
	(void)value;
	/* This one is the last thing that `enet_host_create` sets. */
	if (option == ENET_SOCKOPT_SNDBUF && receiving == ENET_SOCKET_NULL) {
		ee_thread_t info;
		memset(&info, 0, sizeof(info));
		info.func = (void *)Receive;
		info.stack = stack;
		info.stack_size = sizeof(stack);
		info.gp_reg = &_gp;
		info.initial_priority = ThreadPriority;
		StopReceiving();
		written = taken = 0;
		connection++;
		full = 0;
		thread = CreateThread(&info);
		if (thread < 0)
			return -1;
		receiving = socket;
		StartThread(thread, NULL);
	}
	return 0;
}
int enet_socket_get_option(ENetSocket socket, ENetSocketOption option, int *value) {
	(void)socket;
	(void)option;
	*value = 0;
	return 0;
}

/* Servers and streams are not needed. */
int enet_socket_listen(ENetSocket socket, int backlog) {
	(void)socket;
	(void)backlog;
	return -1;
}
int enet_socket_connect(ENetSocket socket, const ENetAddress *address) {
	(void)socket;
	(void)address;
	return -1;
}
ENetSocket enet_socket_accept(ENetSocket socket, ENetAddress *address) {
	(void)socket;
	(void)address;
	return ENET_SOCKET_NULL;
}
int enet_socket_shutdown(ENetSocket socket, ENetSocketShutdown how) {
	(void)socket;
	(void)how;
	return -1;
}

void enet_socket_destroy(ENetSocket socket) {
	if (socket == ENET_SOCKET_NULL)
		return;
	if (socket == receiving)
		StopReceiving();
	close(socket);
}

int enet_socket_send(ENetSocket socket, const ENetAddress *address, const ENetBuffer *buffers,
                     size_t bufferCount) {
	/* lwIP wants it in one piece */
	static enet_uint8 whole[ENET_PROTOCOL_MAXIMUM_MTU];
	struct sockaddr_in to;
	size_t length = 0, i;
	int sent;
	for (i = 0; i < bufferCount; i++) {
		if (length + buffers[i].dataLength > sizeof(whole))
			return -1;
		memcpy(whole + length, buffers[i].data, buffers[i].dataLength);
		length += buffers[i].dataLength;
	}
	ToSocketAddress(address, &to);
	sent = sendto(socket, whole, length, 0, (struct sockaddr *)&to, sizeof(to));
	/* What does not get out now is sent again, like everything that gets lost. */
	return sent < 0 ? 0 : sent;
}

int enet_socket_receive(ENetSocket socket, ENetAddress *address, ENetBuffer *buffers,
                        size_t bufferCount) {
	const Slot *slot;
	int length;
	(void)socket;
	(void)bufferCount;
	if (written == taken)
		return 0;
	asm volatile("" ::: "memory");
	slot = &slots[taken % NumSlots];
	length = slot->length;
	if (length > (int)buffers[0].dataLength)
		length = (int)buffers[0].dataLength;
	memcpy(buffers[0].data, slot->data, length);
	if (address) {
		address->host = slot->from.sin_addr.s_addr;
		address->port = ENET_NET_TO_HOST_16(slot->from.sin_port);
	}
	asm volatile("" ::: "memory");
	taken++;
	if (full) {
		full = 0;
		WakeupThread(thread);
	}
	return length;
}

int enet_socketset_select(ENetSocket maxSocket, ENetSocketSet *readSet, ENetSocketSet *writeSet,
                          enet_uint32 timeout) {
	(void)maxSocket;
	(void)readSet;
	(void)writeSet;
	(void)timeout;
	return -1;
}

int enet_socket_wait(ENetSocket socket, enet_uint32 *condition, enet_uint32 timeout) {
	const enet_uint32 start = Milliseconds();
	(void)socket;
	if (*condition & ENET_SOCKET_WAIT_SEND) {
		*condition = ENET_SOCKET_WAIT_SEND;
		return 0;
	}
	while (written == taken && Milliseconds() - start < timeout)
		DelayThread(1000);
	*condition = written != taken ? ENET_SOCKET_WAIT_RECEIVE : ENET_SOCKET_WAIT_NONE;
	return 0;
}
