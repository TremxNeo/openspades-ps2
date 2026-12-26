// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <vector>

#include <Core/Math.h>

#include "gfx.h"

namespace ps2 {
	/**
	 * Shots as they fly over a map: `client::MapViewTracer`. As there, these are the shots of
	 * everybody, on both teams.
	 */
	class MapTracers {
	public:
		void Clear() { lines.clear(); }
		/** `speed` is in blocks per second. */
		void Add(spades::Vector3 from, spades::Vector3 to, float speed);
		void Update(float dt);
		/** Each of them has been there for at least one picture. The block `x0`, `y0` of the
		 * map is at `left`, `top`, and a block is `scaleX` by `scaleY` big. */
		void Draw(Gfx &gfx, float x0, float y0, float left, float top, float scaleX, float scaleY,
		          float width, float height) const;

	private:
		/** In a full match with 32 players who all shoot, there are about 60. */
		enum { MostLines = 96 };
		struct Line {
			float x, y, directionX, directionY, length;
			/** Where its end is, how much of the way one sees at once, and blocks per second. */
			float position, shown, speed;
			bool isNew;
		};
		std::vector<Line> lines;
	};
} // namespace ps2
