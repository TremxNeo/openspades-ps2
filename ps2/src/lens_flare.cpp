// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "lens_flare.h"

#include <algorithm>
#include <cmath>

#include "assets.h"
#include "surface_map.h"

using spades::MakeVector3;
using spades::Vector3;

namespace ps2 {
	void LensFlare::Update(float dt, Vector3 eye, const SurfaceMap &surface,
	                       bool hidden) {
		// the desktop version looks at the depth buffer; a few lines of sight will do
		static const float offsets[5][2] = {{0.f, 0.f}, {.03f, 0.f}, {-.03f, 0.f}, {0.f, .03f},
		                                    {0.f, -.03f}};
		const float distance = eye.z - surface.HighestZ() + 1.f;
		// one after the other, because these are long ways
		next = (next + 1) % 5;
		const float(&offset)[2] = offsets[next];
		open[next] = distance <= 0.f || surface.IsVisible(eye, eye + MakeVector3(offset[0], -1.f,
		                                                                          -1.f + offset[1]) *
		                                                               distance);
		const float change =
		  hidden ? -visible : (open[0] + open[1] + open[2] + open[3] + open[4]) * 0.2f - visible;
		visible += change * std::min(dt * 12.f, 1.f);
	}

	void LensFlare::Draw(Gfx &gfx, const Camera &cam) const {
		const Vector3 sun =
		  cam.ToView(MakeVector3(cam.x, cam.y, cam.z) + MakeVector3(0.f, -1.f, -1.f));
		if (sun.z <= 0.01f)
			return;
		// where it is in the picture, -1 to 1
		const float sunX = sun.x / (sun.z * cam.tanX), sunY = sun.y / (sun.z * cam.tanY);
		const float edge = std::max(fabsf(sunX), fabsf(sunY));
		const float strength = visible * std::min((1.3f - edge) * 4.f, 1.f);
		if (strength < 0.02f)
			return;

		// round on the screen, whatever its shape is
		const float unitY = 0.01f * ViewH * 0.5f;
		const float unitX = unitY * (ViewW / ViewH) * (cam.tanY / cam.tanX);
		/**
		 * `position` is where on the line from the centre of the picture to the sun,
		 * which is at 1. Sizes are multiplied by it as well.
		 */
		auto draw = [&](const SheetRect &r, float position, float width, float height, float red,
		                float green, float blue) {
			const float most = std::max(red, std::max(green, blue));
			const uint32_t alpha =
			  static_cast<uint32_t>(std::min(most * strength, 1.f) * 128.f + 0.5f);
			if (!alpha)
				return;
			const float x = ViewW * 0.5f * (1.f + sunX * position),
			            y = ViewH * 0.5f * (1.f + sunY * position);
			const float w = width * unitX * position, h = height * unitY * position;
			// the GS only takes 2048 pixels each way
			if (fabsf(x) + fabsf(w) > 2000.f || fabsf(y) + fabsf(h) > 1200.f)
				return;
			const float scale = 128.f / most;
			const float xy[8] = {x - w, y - h, x + w, y - h, x - w, y + h, x + w, y + h};
			gfx.ImageQuad(xy, r.x, r.y, r.w, r.h,
			              RGBA(static_cast<uint32_t>(red * scale), static_cast<uint32_t>(green * scale),
			                   static_cast<uint32_t>(blue * scale), alpha),
			              true);
		};

		const float around = sunX * sunX + sunY * sunY;
		draw(FlareStarRect, 1.f, 256.f, 256.f, .04f, .027f, .032f);
		draw(BallRect, 1.f, 64.f, 64.f, .3f, .27f, .24f);
		draw(BallRect, 1.f, 32.f, 32.f, .5f, .45f, .4f);
		draw(BallRect, 1.f, 16.f, 16.f, .8f, .72f, .64f);
		draw(BallRect, 1.f, 5.f, 5.f, 1.f, .9f, .8f);
		draw(BallRect, 1.f, 256.f, 8.f, .1f, .045f, .08f);

		// reflections between the lenses
		draw(FlareSpotRect, -.4f, 18.f, 18.f, 1.f, .9f, .8f);
		draw(FlareSpotRect, -.39f, 6.f, 6.f, .3f, .27f, .24f);
		draw(FlareSpotRect, -.3f, 6.f, 6.f, 1.f, .9f, .8f);
		draw(FlareSpotRect, .6f, 12.f, 12.f, .3f, .27f, .24f);
		draw(FlareRingRect, 2.3f, 96.f, 96.f, .2f, .15f, .1f);
		draw(FlareRingRect, .8f, 128.f, 128.f, .1f, .06f, .03f);
		draw(FlareCircleRect, .5f, 18.f, 18.f, .3f, .27f, .24f);
		const float far = std::min(around * 3.2f, 1.f), size = 50.f + far * 60.f;
		draw(FlareCircleRect, -2.f, size, size, .35f * far, .2f * far, .1f * far);
	}
} // namespace ps2
