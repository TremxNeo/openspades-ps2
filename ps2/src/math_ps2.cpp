// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// These take the place of the C library's functions, which work on the bits of a number
// and need several times as long. Physics and drawing call them thousands of times.

#include <cmath>

extern "C" {
	float floorf(float v) {
		if (fabsf(v) >= 8388608.f)
			return v; // has no fraction
		const float whole = static_cast<float>(static_cast<int>(v));
		return whole > v ? whole - 1.f : whole;
	}
	float ceilf(float v) {
		if (fabsf(v) >= 8388608.f)
			return v;
		const float whole = static_cast<float>(static_cast<int>(v));
		return whole < v ? whole + 1.f : whole;
	}
}
