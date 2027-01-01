// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <memory>
#include <vector>

#include <Client/World.h>
#include <Core/Math.h>

#include "assets.h"
#include "camera.h"
#include "corpse.h"
#include "model.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * Players as others see them, with flags and bases: the third person half of
	 * `client::ClientPlayer` with the movements of ZeroSpades, and `Client::DrawCTFObjects` and `DrawTCObjects`.
	 */
	class Bodies {
	public:
		explicit Bodies(const Assets &assets);
		~Bodies();

		void Update(float dt, spades::client::World &world);
		void WeaponFired(spades::client::Player &player);
		/** How much a player sprints, 0 to 1. */
		float GetSprintState(spades::client::Player &player) const;
		/** Where the barrel ends. */
		spades::Vector3 GetMuzzle(spades::client::Player &player) const;
		/** Where empty shells come out. */
		spades::Vector3 GetEjectPosition(spades::client::Player &player) const;

		/**
		 * @param hidden is the player whose eyes these are, or -1. Of that one, only the
		 * shadow is drawn, and what they see of themselves when they look down.
		 * @param distance is how far one can see.
		 */
		void Draw(ModelRenderer &renderer, const Camera &cam, spades::client::World &world,
		          const Corpses &corpses, const SurfaceMap &surface, const Atmosphere &atmosphere,
		          int hidden, float distance) const;

		/**
		 * Whether a player, a dead body, a tent or the intel is on the way from `from` to `to`.
		 * @param viewer and @param other are players who do not count, or -1.
		 */
		bool IsInWay(spades::client::World &world, const Corpses &corpses, spades::Vector3 from,
		             spades::Vector3 to, int viewer, int other) const;

		/** One player, wherever they are. */
		void DrawBody(ModelRenderer &renderer, const Camera &cam, spades::client::World &world,
		              spades::client::Player &player) const;

	private:
		struct Parts;
		struct Models;
		struct Pose {
			spades::Matrix4 head, torso, arms, legs[2];
		};
		struct State {
			float sprint = 0.f;
			/** Seconds that the shot still lights up the muzzle. */
			float flash = 0.f;
		};
		std::unique_ptr<Models> models;
		std::vector<State> states;

		Pose GetPose(spades::client::Player &player) const;
		/** Calls `draw` with each model, its matrix, and its custom colour. */
		template <class Fn>
		void ForEachPart(spades::client::World &world, spades::client::Player &player,
		                 const Parts &parts, Fn draw) const;
		void DrawObjects(ModelRenderer &renderer, const Camera &cam, spades::client::World &world,
		                 const SurfaceMap &surface, float distance) const;
		/** Calls `draw` with each flag and base: its model, place, size and colour. */
		template <class Fn> void ForEachObject(spades::client::World &world, Fn draw) const;
	};
} // namespace ps2
