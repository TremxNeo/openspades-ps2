// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include <Client/GameMap.h>
#include <Core/Math.h>

#include "atmosphere.h"
#include "camera.h"
#include "dots.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * A piece with six sides that tumbles through the air, rolls and comes to rest: what is
	 * left of a block, or an empty shell. Like for a `Dot`, VU0 does nearly all of the work,
	 * and loads four numbers at a time in this order.
	 */
	struct alignas(16) Brick {
		float x, y, z;
		/** In seconds. It fades away in the last one. */
		float timeLeft;
		float velocityX, velocityY, velocityZ;
		/** How much of the player's gravity it feels. */
		float gravity;
		/** Two of its axes, 1 long. The third is across both. */
		float axisX[3];
		/** How much of the speed it loses in a second. */
		float drag;
		float axisY[3];
		/** Not 0 if it makes a noise when it hits something for the first time. */
		float noise;
		/** The axis that it turns around, as long as the angle per second. */
		float spin[3];
		/** The ball that hits the map in its place. */
		float radius;
		/** Half its size along each of its axes. */
		float half[3];
		/** Without the light. */
		uint32_t color;
		/** The colour as it is lit, each 0 to 255. */
		float r, g, b;
		/** No corner is further away than this. */
		float reach;
	};

	/** What `MoveBrick` needs to know about the time that has passed. */
	struct BrickStep : DotStep {
		float half = .5f, more = 1.5f, unused[2] = {};

		explicit BrickStep(float dt) : DotStep(dt) {}
	};
	/**
	 * Turns it. Lets it fly on as well if its ball touches the same blocks as before, and
	 * returns true. Otherwise it is up to the caller to look what is there.
	 */
	bool MoveBrick(Brick &brick, const BrickStep &step);

	struct BrickView : DotView {
		/** A large number, and how bright a side is by where it looks: a + b * (y + z). */
		alignas(16) float large;
		float bright, slope;
		/** How much further away than its size something has to be. */
		float away;

		BrickView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
		          float corner, float depth, float mostDepth);

		/** 64-bit words for each of them. */
		enum { Words = 12 };
		/**
		 * Writes the three sides that one can see, as a fan around the closest corner:
		 * PRIM, RGBAQ, XYZ2 four times, RGBAQ, XYZ2 twice, RGBAQ, XYZ2 twice. Returns how many
		 * bricks there are. `prim` is what goes to PRIM.
		 */
		int Draw(const Brick *bricks, int count, uint64_t prim, uint64_t *out) const;
	};

	/** All of them. */
	class Bricks {
	public:
		enum { Max = 384 };
		enum class Event { None, Noise, Splash };

		Bricks(const spades::client::GameMap &map, const SurfaceMap &surface)
		    : map(map), surface(surface) {}

		void Clear() { count = 0; }
		/** It turns in a random way at first. If there are too many, the oldest one goes. */
		Brick &Add(spades::Vector3 position, spades::Vector3 velocity, spades::Vector3 half,
		           uint32_t color, float time);
		/**
		 * `gone` is around the blocks that have disappeared, if there are any. Calls
		 * `hit(brick, event)` with those that fall into the water, or have a noise to make.
		 */
		template <class Fn> void Update(float dt, const spades::AABB3 *gone, Fn hit) {
			const BrickStep step(dt);
			for (int i = 0; i < count;) {
				Brick &b = bricks[i];
				const Event event = Move(b, step, gone);
				if (event != Event::None)
					hit(b, event);
				if (b.timeLeft > 0.f)
					i++;
				else
					b = bricks[--count];
			}
		}

		const Brick *Get() const { return bricks; }
		int GetCount() const { return count; }

	private:
		const spades::client::GameMap &map;
		const SurfaceMap &surface;
		Brick bricks[Max];
		int count = 0;
		/** Which one makes room for the next. */
		int oldest = 0;

		Event Move(Brick &, const BrickStep &, const spades::AABB3 *gone);
		/** Returns whether there was something. */
		bool Hit(Brick &, float dt);
		/** Lets it lie flat on one of its sides. */
		void Settle(Brick &, float dt);
		void Light(Brick &) const;
	};
} // namespace ps2
