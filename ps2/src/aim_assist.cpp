// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "aim_assist.h"

#include <algorithm>
#include <cmath>

#include <Client/GameMap.h>
#include <Client/Player.h>

using spades::MakeVector3;
using spades::Vector3;
using spades::client::Player;
using spades::client::World;

namespace ps2 {
	namespace {
		/** How far a body reaches from its middle, in blocks. */
		constexpr float BodyRadius = 0.4f;
		/** It begins this far beside the body: in blocks, or in radians for those far away. */
		constexpr float Margin = 0.3f, MarginAngle = 0.025f;
		/** With less than this left of its colours, somebody in the fog cannot be made out. */
		constexpr float Hidden = 0.25f, Clear = 0.5f;
		/** It takes a tenth of a second to come or go. */
		constexpr float Rate = 10.f;

		float Clamp(float v) { return std::max(0.f, std::min(v, 1.f)); }
	} // namespace

	float AimAssist::GetTarget(World &world, Player &player, Vector3 front, float zoom,
	                           const Atmosphere &air) {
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
				const float v = Clamp(1.f - beside / std::max(Margin, MarginAngle / zoom * ahead));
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
			most = std::max(most, on(std::max(0.f, std::min(t, height))));
			// perhaps only the head looks out from behind something
			most = std::max(most, on(0.f));
		}
		return most;
	}

	float AimAssist::Update(float dt, World &world, Player &player, Vector3 front, float zoom,
	                        const Atmosphere &air) {
		const float target = GetTarget(world, player, front, zoom, air);
		amount += std::max(-Rate * dt, std::min(target - amount, Rate * dt));
		return amount;
	}
} // namespace ps2
