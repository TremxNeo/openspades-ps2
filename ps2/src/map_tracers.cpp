// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "map_tracers.h"

#include <algorithm>
#include <cmath>

#include "assets.h"

using spades::Vector3;

namespace ps2 {
	void MapTracers::Add(Vector3 from, Vector3 to, float speed) {
		const float dx = to.x - from.x, dy = to.y - from.y, length = sqrtf(dx * dx + dy * dy);
		if (length < .5f || lines.size() >= MostLines)
			return;
		// for how long the eye sees it in one place, and how much of that has already passed
		constexpr float Shutter = 1.f / 10.f, MostEarlier = 1.f / 10.f;
		Line line = {from.x, from.y, dx / length, dy / length, length, 0.f, Shutter * speed, speed, true};
		line.position =
		  std::min(length, MostEarlier * spades::SampleRandomFloat() * speed - line.shown);
		lines.push_back(line);
	}

	void MapTracers::Update(float dt) {
		for (std::size_t i = 0; i < lines.size();) {
			Line &line = lines[i];
			if (!line.isNew)
				line.position += dt * line.speed;
			line.isNew = false;
			if (line.position > line.length) {
				line = lines.back();
				lines.pop_back();
			} else {
				i++;
			}
		}
	}

	void MapTracers::Draw(Gfx &gfx, float x0, float y0, float left, float top, float scaleX,
	                      float scaleY, float width, float height) const {
		constexpr float HalfWidth = 1.75f;
		for (const Line &line : lines) {
			float start = std::max(line.position, 0.f),
			      end = std::min(line.position + line.shown, line.length);
			// from here on, everything is in pixels of the window
			const float ax = (line.x - x0) * scaleX, ay = (line.y - y0) * scaleY,
			            dx = line.directionX * scaleX, dy = line.directionY * scaleY;
			const auto clip = [&](float from, float way, float size) {
				if (fabsf(way) < 1.e-4f) {
					if (from < 0.f || from > size)
						end = start;
					return;
				}
				const float a = -from / way, b = (size - from) / way;
				start = std::max(start, std::min(a, b));
				end = std::min(end, std::max(a, b));
			};
			// all of its width stays inside
			clip(ax - HalfWidth, dx, width - HalfWidth * 2.f);
			clip(ay - HalfWidth, dy, height - HalfWidth * 2.f);
			if (end <= start)
				continue;
			const float x1 = left + ax + dx * start, y1 = top + ay + dy * start,
			            x2 = left + ax + dx * end, y2 = top + ay + dy * end;
			const float scale = HalfWidth / sqrtf(dx * dx + dy * dy);
			const float nx = -dy * scale, ny = dx * scale;
			const float xy[8] = {x1 - nx, y1 - ny, x2 - nx, y2 - ny, x1 + nx, y1 + ny, x2 + nx, y2 + ny};
			gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h, RGBA(128, 102, 77), false);
		}
	}
} // namespace ps2
