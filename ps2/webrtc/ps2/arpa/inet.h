/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../../LICENSE.
 *
 * PS2SDK's, and what it lacks: `system_ps2.cpp`. */
#pragma once

#include_next <arpa/inet.h>

#ifndef INET6_ADDRSTRLEN
#define INET6_ADDRSTRLEN 46
#endif

#ifdef __cplusplus
extern "C" {
#endif
/* Only for IPv4: other addresses are none. */
int inet_pton(int family, const char *text, void *out);
const char *inet_ntop(int family, const void *address, char *out, socklen_t size);
#ifdef __cplusplus
}
#endif
