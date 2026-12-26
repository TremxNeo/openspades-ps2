/* OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
 *
 * libsodium looks for the best code for the processor and for the system's random numbers when
 * it starts. Only the plain code is in here, and the numbers come from `system.h`. */
#include <stdlib.h>

#include <sodium/core.h>
#include <sodium/randombytes.h>

#include "system.h"

int sodium_init(void) { return 0; }
void sodium_misuse(void) { abort(); }

void randombytes_buf(void *const out, const size_t size) { webrtc_random(out, size); }
uint32_t randombytes_random(void) {
	uint32_t r;
	webrtc_random(&r, sizeof(r));
	return r;
}
uint32_t randombytes_uniform(const uint32_t limit) {
	uint32_t r;
	if (limit < 2)
		return 0;
	/* so that no number is more likely than another */
	do {
		r = randombytes_random();
	} while (r < (1U + ~limit) % limit);
	return r % limit;
}
