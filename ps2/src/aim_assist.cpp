// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "aim_assist.h"

#include <algorithm>
#include <cmath>

#include <Client/GameMap.h>
#include <Client/Player.h>

#include "settings.h"

using spades::MakeVector3;
using spades::Vector3;
using spades::client::Player;
using spades::client::World;

namespace ps2 {
	namespace {
		/** How far a body reaches from its middle, in blocks. */
		constexpr float BodyRadius = 0.4f;
		struct Strength {
			/** How much slower the view turns on somebody. */
			float most;
			/** It begins this far beside the body: in blocks, or in radians for those far away. */
			float margin, marginAngle;
		};
		constexpr Strength Strengths[Settings::NumAssists] = {
		  {0.f, 0.3f, 0.025f}, {0.4f, 0.3f, 0.025f}, {0.6f, 0.5f, 0.045f}, {0.75f, 0.7f, 0.065f}};
		/** With less than this left of its colours, somebody in the fog cannot be made out. */
		constexpr float Hidden = 0.25f, Clear = 0.5f;
		/**
		 * Per second. It has to be there at once: with a quick turn, the crosshair is on
		 * somebody far away for a tenth of a second only. It goes more slowly.
		 */
		constexpr float Come = 40.f, Go = 8.f;

		float Clamp(float v) { return std::max(0.f, std::min(v, 1.f)); }
	} // namespace

	float AimAssist::GetTarget(World &world, Player &player, Vector3 front, float zoom,
	                           const Atmosphere &air, int strength) {
		const Strength &wanted = Strengths[strength];
		const Vector3 eye = player.GetEye();
		float most = 0.f;
		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			auto other = world.GetPlayer(static_cast<unsigned int>(i));
			if (!other || &*other == &player || other->IsSpectator() || !other->IsAlive() ||
			    other->GetTeamId() == player.GetTeamId())
				continue;

			// from the middle of the head to the feet, as in `Player::GetHitBoxes`
			const Vector3 head = other->GetEye() - eye + MakeVector3(0, 0, -0.1f);
			const float height = other->GetInput().crouch ? 1.4f : 2.1f;
			// how much of the crosshair is on what is `t` below the head
			auto on = [&](float t) {
				const Vector3 to = head + MakeVector3(0, 0, t);
				const float ahead = Vector3::Dot(to, front);
				if (ahead < 1.f)
					return 0.f;
				const float beside = (to - front * ahead).GetLength() - BodyRadius;
				const float v = Clamp(1.f - beside / std::max(wanted.margin, wanted.marginAngle / zoom * ahead));
				const float seen = air.GetFog(sqrtf(to.x * to.x + to.y * to.y)).g;
				const float result = v * Clamp((seen - Hidden) / (Clear - Hidden));
				if (result <= most)
					return 0.f;
				// `CastRay` does not look all of the way if it is slanted
				const int steps = static_cast<int>(fabsf(to.x) + fabsf(to.y) + fabsf(to.z)) + 1;
				const auto wall = world.GetMap()->CastRay2(eye, to, steps);
				if (wall.hit && Vector3::Dot(wall.hitPos - eye, to) < Vector3::Dot(to, to))
					return 0.f;
				return result;
			};
			// The part of the body next to the crosshair: along the body, only what is
			// across the line of sight counts.
			const float down = front.z, across = 1.f - down * down;
			const float level = Vector3::Dot(head, front);
			const float t = across > 0.01f ? (level * down - head.z) / across : 0.f;
			float here = on(std::max(0.f, std::min(t, height)));
			// perhaps only the head looks out from behind something
			here = std::max(here, on(0.f));
			if (here <= most)
				continue;
			most = here;

			// how fast they pass by, also because the player walks
			const Vector3 v = (other->GetVelocity() - player.GetVelocity()) * 32.f;
			const float level2 = std::max(head.x * head.x + head.y * head.y, 1.f);
			const float away = sqrtf(level2), z = head.z + std::max(0.f, std::min(t, height));
			help.yaw = (head.x * v.y - head.y * v.x) / level2;
			help.pitch = (v.z * away - z * (head.x * v.x + head.y * v.y) / away) / (level2 + z * z);
		}
		return most;
	}

	AimAssist::Help AimAssist::Update(float dt, World &world, Player &player, Vector3 front,
	                                  float zoom, const Atmosphere &air, int strength) {
		const float target = GetTarget(world, player, front, zoom, air, strength);
		amount += std::max(-Go * dt, std::min(target - amount, Come * dt));
		help.slower = amount * MostFor(strength);
		return help;
	}

	float AimAssist::MostFor(int strength) { return Strengths[strength].most; }
} // namespace ps2
