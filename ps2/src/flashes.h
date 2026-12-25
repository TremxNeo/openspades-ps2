// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <vector>

#include <Core/Math.h>

#include "atmosphere.h"
#include "camera.h"
#include "gfx.h"

namespace spades {
	namespace client {
		class GameMap;
	}
} // namespace spades

namespace ps2 {
	class SurfaceMap;

	/**
	 * Light that is gone in a moment, from explosions and shots: what `Client::MuzzleFire` and
	 * `Client::GrenadeExplosion` do with `DynamicLightParam`.
	 */
	class Flashes {
	public:
		void Clear() { flashes.clear(); }
		/** The light is `strength` times as strong as the sun, and fades within `time` seconds. */
		void Add(spades::Vector3 origin, float radius, float strength, float time);
		void Update(float dt);

		/** What something in this place gets, on top of any other light. */
		spades::Vector3 LightAt(spades::Vector3 position) const;

		/** For `Gfx::Shine`: the blocks around them. */
		void AddTriangles(std::vector<SolidVertex> &triangles, const spades::client::GameMap &map,
		                  const SurfaceMap &surface, const Camera &cam, const Atmosphere &atmosphere,
		                  bool canHideLight);

	private:
		enum { MaxFlashes = 4, MaxFaces = 320 };
		/** One side of a block, and how much of the light its corners get. */
		struct Face {
			int16_t x, y;
			int8_t z;
			BlockSide side;
			bool visible;
			uint8_t bright[4];
		};
		struct Flash {
			spades::Vector3 origin;
			float radius, strength;
			float time, timeLeft;
			bool found;
			std::vector<Face> faces;
		};
		std::vector<Flash> flashes;

		static void FindFaces(Flash &flash, const spades::client::GameMap &map,
		                      const SurfaceMap &surface);
	};
} // namespace ps2
