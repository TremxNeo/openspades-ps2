/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
 *
 * libjuice finds the way to the other side. It brings threads of its own and calls that lwIP
 * does not have, so `ice.c` stands in for its `conn.c`: `rtc.cpp` says when to go on. */
#pragma once

#include <juice/juice.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The socket, or -1 if there is none yet. */
int webrtc_ice_socket(juice_agent_t *agent);
/* Takes what has arrived, and does what is due. */
void webrtc_ice_update(juice_agent_t *agent);

/* From `rtc.cpp`: held by whoever uses any of this, and by the same thread more than once. */
void webrtc_lock(void);
void webrtc_unlock(void);

#ifdef __cplusplus
}
#endif
