/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
 *
 * ngnet can also open a room for a game that runs here. The console only joins them, so what is
 * needed for a room of one's own is missing. */
#include <stdint.h>

uint16_t ngnet_webrtc_port(void) { return 0; }
void ngnet_rtc_offer(const char *id, const char *sdp, const char *ip) {
	(void)id;
	(void)sdp;
	(void)ip;
}
