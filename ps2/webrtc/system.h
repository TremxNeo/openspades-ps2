/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
 *
 * What WebRTC needs from the machine: `system_ps2.cpp` and `system_host.cpp`. Several threads
 * use these. Addresses are in network byte order. */
#pragma once

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Milliseconds since some time before the start. */
uint64_t webrtc_now(void);
/* Seconds since 1970, as the internet knows them: a console's clock can be anything. */
long long webrtc_time(long long *out);
/* Finds out what `webrtc_time` says, if that takes something. Waits for it. */
void webrtc_find_time(void);
/* For keys. */
void webrtc_random(void *out, size_t size);
/* Something has happened just now that nobody could know the exact time of. */
void webrtc_stir(const void *data, size_t size);

/* Finds an address by its name, and waits for it. 0 if there is none. */
int webrtc_resolve(const char *name, uint32_t *address);
/* Of this machine in its own network. 0 if there is none. */
uint32_t webrtc_own_address(void);

/* A socket that never waits, or -1. */
int webrtc_open_socket(int stream);
void webrtc_close_socket(int socket);
/* Whether the last failure of a socket only means that it would have to wait. */
int webrtc_would_wait(void);

/* A thread with room enough on its stack, which comes before the game but after the network. */
int webrtc_pthread_create(pthread_t *thread, const pthread_attr_t *attributes, void *(*run)(void *),
                          void *argument);
/* For the thread that calls this. lwIP keeps only two datagrams for a socket, so during a game it
 * has to take them as they come. Finding the game takes long calculations instead, and those
 * must not keep lwIP from its work. */
void webrtc_put_packets_first(int yes);

#ifdef __cplusplus
}
#endif
