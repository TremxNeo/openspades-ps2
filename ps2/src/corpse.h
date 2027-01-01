// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <memory>
#include <vector>

#include <Client/GameMap.h>
#include <Client/Player.h>
#include <Core/Math.h>

#include "water.h"

namespace ps2 {
	/** The square of how far `point` is from the line that goes from `from` to `from + way`. */
	inline float PoweredDistanceToLine(spades::Vector3 point, spades::Vector3 from,
	                                   spades::Vector3 way) {
		const spades::Vector3 to = point - from;
		const float length = way.GetPoweredLength();
		float along = length > 0.f ? spades::Vector3::Dot(to, way) / length : 0.f;
		along = along < 0.f ? 0.f : along > 1.f ? 1.f : along;
		return (to - way * along).GetPoweredLength();
	}

	/**
	 * The body of somebody who has died: `client::Corpse` as it is in ZeroSpades. It falls
	 * as nine points, with bones between them that keep their length.
	 */
	class Corpse {
	public:
		explicit Corpse(spades::client::Player &player);

		int GetPlayerId() const { return playerId; }
		/** From 0 to 1, for each colour. */
		spades::Vector3 GetColor() const { return color; }

		void Update(float dt, const spades::client::GameMap &map, const WaterWaves &waves);
		/** A body that lies still takes no time until something happens around it. */
		bool IsResting() const { return resting; }

		void AddImpulse(spades::Vector3 velocity);
		/** The shoulders are dragged along. `spin` is how hard the neck snaps, 0 to 1. */
		void AddHeadImpulse(spades::Vector3 velocity, float spin);

		spades::Vector3 GetCenter() const;

		/** Whether it is on the line that goes from `from` to `from + way`. */
		bool IsInWay(spades::Vector3 from, spades::Vector3 way) const;

		/** Where the parts of a player are. Each still has to be made as small as they are. */
		struct Pose {
			spades::Matrix4 torso, head, arms[2], legs[2];
		};
		Pose GetPose() const;

	private:
		enum NodeType {
			// clockwise, as seen from the front
			Torso1,
			Torso2,
			Torso3,
			Torso4,
			Arm1, // at Torso1
			Arm2, // at Torso2
			Leg1, // at Torso3
			Leg2, // at Torso4
			Head,
			NumNodes
		};
		// both as VU0 wants them
		struct alignas(16) Node {
			spades::Vector3 position;
			float unused;
			/** Where it was one step ago. */
			spades::Vector3 last;
			float unused2;
		};
		/** Between the two nodes of the same entry of `Pairs`. */
		struct alignas(16) Constraint {
			float rest;
			/** How far each of the two goes, for an error of 1. */
			float shareA, shareB;
			/** 0 if it only pushes them apart when they are closer than `rest`. */
			float most;
		};
		struct Pair {
			uint8_t a, b;
			/** Always, or only when they come closer than this, or than they are at first. */
			float least;
		};
		enum { NumConstraints = 14 };
		static const Pair Pairs[NumConstraints];

		int playerId;
		spades::Vector3 color;
		/**
		 * The block that all places in here count from. It stays close to the body: a PS2 cuts
		 * off what does not fit into a float, and far from the corner of the map that is so much
		 * that it pushed bodies along for ever.
		 */
		spades::IntVector3 origin;
		Node nodes[NumNodes];
		Constraint constraints[NumConstraints];
		/** Time that has not been simulated yet. */
		float pending = 0.f;
		/** How the head is turned around the neck by a hit, and how fast it goes on. */
		spades::Vector3 headSpin, headSpinSpeed;

		bool resting = false;
		/** Where everything was when somebody last looked if it still moves, and how long ago. */
		spades::Vector3 still[NumNodes];
		float stillTime = 0.f;
		/** For each node, whether something is below it. */
		uint32_t support = 0;

		void Set(NodeType, const spades::Matrix4 &, float x, float y, float z);
		void AddVelocity(int node, spades::Vector3 velocity);
		/** The neck only bends so far away from where the torso points. */
		void BendNeck();
		void Solve();
		void Collide(Node &, float radius, const spades::client::GameMap &) const;
		void Step(const spades::client::GameMap &, const WaterWaves &waves);
		uint32_t FindSupport(const spades::client::GameMap &) const;
		void FollowWithOrigin();
	};

	/** All of them. */
	class Corpses {
	public:
		Corpse &Add(spades::client::Player &player);
		/** The last one of a player, or null. */
		const Corpse *Find(int playerId) const;
		void Remove(int playerId);
		void Clear() { corpses.clear(); }

		/** `eye` decides who has to go if there are too many. */
		void Update(float dt, const spades::client::GameMap &map, const WaterWaves &waves,
		            spades::Vector3 eye);
		/** An explosion moves them, too. */
		void Blast(spades::Vector3 origin);

		const std::vector<std::unique_ptr<Corpse>> &GetAll() const { return corpses; }

	private:
		/** More than the first number are too many if nobody looks. */
		enum { Many = 6, TooMany = 10 };
		std::vector<std::unique_ptr<Corpse>> corpses;
	};
} // namespace ps2
