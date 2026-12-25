// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "smoothing.h"

#include <algorithm>

namespace ps2 {
	namespace {
		/** What leaves some time for a view with more in it, and what is nearly too much. */
		constexpr float GoodTime = 0.0145f, LongTime = 0.0160f;
		/** Everything that is only drawn once takes about as long as this many samples. */
		constexpr float Rest = 0.2f;
	} // namespace

	float SmoothingControl::GetTimeWith(int n) const {
		return draw * (n + Rest) / (samples + Rest);
	}

	void SmoothingControl::Change(int n) {
		if (n < samples)
			wait = std::min(wait * 2.f, 60.f);
		draw = GetTimeWith(n);
		samples = n;
		sinceChange = 0.f;
	}

	void SmoothingControl::Update(float gameTime, float drawTime, float elapsed, int numFaces,
	                              float pace) {
		game += (gameTime - game) * 0.1f;
		draw += (drawTime - draw) * 0.1f;
		sinceChange += elapsed;
		if (sinceChange < 0.5f)
			return;
		int most = largest;
		if (emulated) {
			// The offline map with four samples has 80000 faces, and runs well on a phone.
			constexpr int MostFaces = 64000, MostSamples = 6;
			most = std::max(1, std::min(MostFaces / std::max(numFaces, 1), std::min(most, +MostSamples)));
		}
		// `Pace` needs some time to notice what has changed
		const bool slow = pace > 1.f && sinceChange > 5.f;
		if (samples > 1 && (draw > LongTime || slow || samples > most)) {
			int n = std::min(samples - 1, most);
			while (n > 1 && GetTimeWith(n) > GoodTime)
				n--;
			Change(n);
		} else if (samples < most && pace <= 1.f && sinceChange > wait) {
			int n = samples;
			while (n < most && GetTimeWith(n + 1) < GoodTime)
				n++;
			if (n > samples)
				Change(n);
		}
	}
} // namespace ps2
