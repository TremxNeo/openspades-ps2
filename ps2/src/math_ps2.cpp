// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// These take the place of the C library's functions, which work on the bits of a number
// and need several times as long. Physics and drawing call them thousands of times.

#include <cmath>

namespace {
	/**
	 * The sine of `v` plus so many quarter turns. The C library's ones take a hundred times as
	 * long for numbers above 200, such as the seconds since the game has started.
	 */
	float SineOfQuarters(float v, int quarters) {
		if (!(fabsf(v) < 1e6f))
			return 0.f;
		const float scaled = v * .636619772f;
		const int turns = static_cast<int>(scaled < 0.f ? scaled - .5f : scaled + .5f);
		const float n = static_cast<float>(turns);
		// pi / 2 in three parts. The first two have so few bits that `n` times them is exact.
		const float x = ((v - n * 1.5703125f) - n * 4.837512969970703e-4f) - n * 7.5497899487686e-8f;
		const float xx = x * x;
		quarters += turns;
		const float sine =
		  quarters & 1
		    ? 1.f - xx * .5f +
		        xx * xx * (4.16666456e-2f + xx * (-1.38873162e-3f + xx * 2.44331571e-5f))
		    : x + x * xx * (-1.66666546e-1f + xx * (8.33216087e-3f + xx * -1.95152959e-4f));
		return quarters & 2 ? -sine : sine;
	}
} // namespace

extern "C" {
	float sinf(float v) { return SineOfQuarters(v, 0); }
	float cosf(float v) { return SineOfQuarters(v, 1); }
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
