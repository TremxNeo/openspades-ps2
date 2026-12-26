// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <Client/GameMap.h>
#include <Client/Player.h>
#include <Core/Math.h>

#include "audio.h"
#include "bricks.h"
#include "camera.h"
#include "dots.h"
#include "gfx.h"
#include "model.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * Block fragments, explosions and falling blocks: the port's version of the
	 * local entities in `Sources/Client/Client_LocalEnts.cpp`.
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
		void BlockDestroyFragments(spades::IntVector3 block, uint32_t color,
		                           spades::Vector3 towards = spades::MakeVector3(0, 0, 0));
		void Explosion(spades::Vector3 origin);
		/** How far from its middle a player's splash starts, so that it does not go past the eyes. */
		static constexpr float AroundPlayer = 1.f;
		/**
		 * Something falls into the water. A bullet has a `size` of about 1/2. The drops start
		 * `apart` from the middle.
		 */
		void Splash(spades::Vector3 origin, float size, float apart = 0.f);
		/** The same for a player's step. */
		void Ripple(spades::Vector3 origin);
		/** Where a bullet hits a block whose side looks to `normal`. */
		void Sparks(spades::Vector3 origin, spades::Vector3 normal);
		/** The empty shell from a gun: `GunCasing` on the desktop. */
		void EjectCasing(spades::Vector3 origin, spades::client::Player &owner, bool isLocal);
		/** Somebody was hit. */
		void Blood(spades::Vector3 origin);
		/** The trail of a bullet, which has `speed` blocks per second. */
		void Tracer(spades::Vector3 from, spades::Vector3 to, float speed);
		/** These have lost their hold. They come down in chunks, which burst on the ground. */
		void Fall(const std::vector<spades::IntVector3> &blocks);

		/** Whether it is worth it to show something small there. */
		bool IsNear(spades::Vector3 origin) const;
		/**
		 * How many seconds the CPU has worked on the last picture. If there is little time left,
		 * less of everything gets thrown around.
		 */
		void SetBusy(float seconds);
		/** 1 usually, and less if the CPU is busy. */
		float GetPlenty() const { return plenty; }

		/** What to hear since the last `Update`. */
		struct Noise {
			spades::Vector3 place;
			SoundId sound;
			SoundParam param;
		};
		const std::vector<Noise> &GetNoises() const { return noises; }

		/** How hard explosions shake the camera now, 0 to 1. */
		float GetVibration() const { return vibration; }

		void DrawFalling(ModelRenderer &renderer, const Camera &cam);
		/** The fragments and bricks, which `Gfx::Scene` draws. */
		void AddPieces(Solids &solids) const;
		/** At night, the GS may not know what is in front of them: then this has to look. */
		void DrawTrails(ModelRenderer &renderer, bool look = false);
		/** Only the fragments that glow, for `Gfx::Darken`. */
		void AddSparks(Solids &solids) const;
		void DrawSmoke(Gfx &gfx, const Camera &cam, const Atmosphere &atmosphere);

	private:
		struct Smoke {
			spades::Vector3 position, velocity;
			float radius, growth, growthDrag;
			float age, lifeTime, fadeTime, appearTime;
			float r, g, b, opacity;
			bool glow;
			bool isNew = true, isVisible = false;
		};
		struct Trail {
			spades::Vector3 from, direction;
			float length, speed;
			/** How far the bullet is, and whether that has been shown. */
			float position;
			bool shown;
		};
		struct Chunk;

		enum { MaxFragments = 1024, MaxSmoke = 96, MaxTrails = 32, MaxChunks = 32 };

		spades::client::GameMap &map;
		const SurfaceMap &surface;
		Dot fragments[MaxFragments];
		int numFragments = 0;
		std::vector<Smoke> smoke;
		std::vector<Trail> trails;
		Bricks bricks;
		std::vector<Noise> noises;
		std::vector<std::unique_ptr<Chunk>> falling;
		/** These may still be in the last picture, which the GS draws in the meantime. */
		std::vector<std::unique_ptr<Chunk>> fallen;
		/** Which one makes room for the next if there are too many. */
		int oldestFragment = 0;
		/** Around the blocks that are gone since the last `Update`, if there are any. */
		spades::AABB3 gone;
		bool isGone = false;
		unsigned int smokeTurn = 0;
		float vibration = 0.f, plenty = 1.f;
		/** The part of `count` that there is time for. */
		int Some(int count) const {
			return static_cast<int>(static_cast<float>(count) * plenty + .99f);
		}
		spades::Vector3 lastEye;

		struct Shower {
			int count;
			float speed;
			/** The smallest, and what chance may add. */
			float radius, moreRadius;
			/** The same for how many seconds they last. */
			float time, moreTime;
			float gravity;
			/** How much of the speed is lost in a second: a part, and more for large ones. */
			float drag = 0.f, lessDrag = 0.f;
			bool glow = false;
			/** How far from the middle they start. */
			float apart = 0.f;
		};
		void Throw(const Shower &, spades::Vector3 origin, uint32_t color,
		           spades::Vector3 towards = spades::MakeVector3(0, 0, 0));
		/** Where there is room around a place. */
		spades::Vector3 GetWayOut(spades::Vector3 origin) const;
		Dot &AddFragment(spades::Vector3 position, uint32_t color, bool glow = false);
		/** A fragment gets into another block, or against it. */
		void EnterBlock(Dot &, float dt);
		void Light(Dot &) const;
		/** Coloured dust. */
		void Dust(spades::Vector3 origin, uint32_t color, float radius, float time);
		void AddSmoke(const Smoke &);
		/** Returns false if it has hit something. */
		bool MoveChunk(Chunk &, float dt);
		void Burst(const Chunk &);
	};
} // namespace ps2
