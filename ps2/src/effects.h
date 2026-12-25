// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <Client/GameMap.h>
#include <Core/Math.h>

#include "camera.h"
#include "gfx.h"
#include "model.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * Block fragments, explosions and falling blocks: the port's version of the
	 * local entities in `Sources/Client/Client_LocalEnts.cpp`, with fewer
	 * particles.
	 */
	class Effects {
	public:
		Effects(spades::client::GameMap &map, const SurfaceMap &surface);
		~Effects();

		void Clear();
		void Update(float dt);

		/** A bullet or spade hit a block. */
		void BlockFragments(spades::Vector3 origin, uint32_t color);
		/** A block was destroyed. */
		void BlockDestroyFragments(spades::IntVector3 block, uint32_t color);
		void Explosion(spades::Vector3 origin);
		void Splash(spades::Vector3 origin);
		/** Somebody was hit. */
		void Blood(spades::Vector3 origin);
		/** The trail of a bullet, which has `speed` blocks per second. */
		void Tracer(spades::Vector3 from, spades::Vector3 to, float speed);
		void Fall(const std::vector<spades::IntVector3> &blocks);

		/** How hard explosions shake the camera now, 0 to 1. */
		float GetVibration() const { return vibration; }

		void DrawSolid(ModelRenderer &renderer, const Camera &cam);
		void DrawTrails(ModelRenderer &renderer);
		void DrawSmoke(Gfx &gfx, const Camera &cam, const Atmosphere &atmosphere) const;

		/** True if no block is between the two points. */
		bool IsVisible(spades::Vector3 eye, spades::Vector3 point) const;

	private:
		struct Fragment {
			spades::Vector3 position, velocity;
			float radius, timeLeft, damp, gravity;
			uint32_t color;
		};
		struct Smoke {
			spades::Vector3 position, velocity;
			float radius, growth, growthDamp;
			float age, lifeTime, fadeTime;
			float r, g, b, opacity;
			bool glow;
		};
		struct Trail {
			spades::Vector3 from, direction;
			float length, speed;
			/** How far the bullet is, and whether that has been shown. */
			float position;
			bool shown;
		};
		struct FallingBlock;

		enum { MaxFragments = 128, MaxSmoke = 32, MaxTrails = 32 };

		spades::client::GameMap &map;
		const SurfaceMap &surface;
		std::vector<Fragment> fragments;
		std::vector<Smoke> smoke;
		std::vector<Trail> trails;
		std::vector<std::unique_ptr<FallingBlock>> falling;
		/** These may still be in the last picture, which the GS draws in the meantime. */
		std::vector<std::unique_ptr<FallingBlock>> fallen;
		std::size_t oldestFragment = 0;
		float vibration = 0.f;
		spades::Vector3 lastEye;

		void AddFragment(const Fragment &);
		void AddSmoke(const Smoke &);
		bool UpdateFalling(FallingBlock &, float dt);
	};
} // namespace ps2
