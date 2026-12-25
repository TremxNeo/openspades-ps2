// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Core/Math.h>

#include "camera.h"
#include "gfx.h"

namespace ps2 {
	class Effects;

	/** The sun and what a lens makes of it, after `Sources/Draw/GLLensFlareFilter.cpp`. */
	class LensFlare {
	public:
		/** `highestZ` is where the sky begins. */
		void Update(float dt, spades::Vector3 eye, int highestZ, const Effects &effects);
		void Draw(Gfx &gfx, const Camera &cam) const;

	private:
		/** How much of the sun is not hidden, 0 to 1. */
		float visible = 0.f;
		/** Which lines of sight to it are open, and the last one that was looked at. */
		bool open[5] = {};
		int next = 0;
	};
} // namespace ps2
