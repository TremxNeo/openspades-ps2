// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The compiler includes this before everything else that is C++, for the console. `floorf` and
// `ceilf` are a few instructions, but a call to the C library's ones takes many times as long,
// and collisions need thousands of them for each frame.
#pragma once

#if defined(_EE) && defined(__cplusplus)
#include <math.h>

/** Numbers this large have no fraction, and may not fit into an integer. */
#define PS2_WHOLE 8388608.f

extern "C" {
extern inline __attribute__((gnu_inline, always_inline, artificial)) float floorf(float v) {
	if (__builtin_expect(__builtin_fabsf(v) >= PS2_WHOLE, 0))
		return v;
	const int whole = static_cast<int>(v);
	const float back = static_cast<float>(whole);
	return back > v ? back - 1.f : back;
}
extern inline __attribute__((gnu_inline, always_inline, artificial)) float ceilf(float v) {
	if (__builtin_expect(__builtin_fabsf(v) >= PS2_WHOLE, 0))
		return v;
	const int whole = static_cast<int>(v);
	const float back = static_cast<float>(whole);
	return back < v ? back + 1.f : back;
}
}
#endif
