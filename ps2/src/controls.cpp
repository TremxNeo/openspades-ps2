// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "controls.h"

#include <algorithm>
#include <cmath>

using spades::client::Player;
using spades::client::PlayerInput;

namespace ps2 {
	namespace {
		// Old sticks rest away from the centre and no longer reach the edge.
		constexpr float LookDeadZone = 0.2f, LookEdge = 0.92f;
		constexpr float MoveDeadZone = 0.3f;

		/** Radians per second with the stick at the edge. */
		constexpr float YawSpeed = 2.7f, PitchSpeed = 1.9f;
		/** Turning around gets this much faster while the stick stays at the edge. */
		constexpr float YawBoost = 2.6f, BoostTime = 0.3f;
		/** The view through the sights, which are for small movements. */
		constexpr float AimingSpeed = 0.85f;

		constexpr float JumpMemory = 0.12f, SprintMemory = 0.3f;
		/**
		 * To a server, walking quietly is the V key, and many mark a place on the maps of the
		 * team when it is pressed twice within half a second. The stick must never do that. So
		 * passing through a light push is not one yet, and there is this much time between two.
		 */
		constexpr float LightTime = 0.08f, QuietAgainTime = 0.7f;

		/** Steps 1 to 10; 5 is normal speed. */
		float SpeedFactor(int step) { return powf(1.18f, static_cast<float>(step - 5)); }

		/** Ignores a small sideways part, so that straight lines are easy. */
		float Straighten(float v) {
			const float m = std::max(fabsf(v) - 0.1f, 0.f) / 0.9f;
			return v < 0.f ? -m : m;
		}
	} // namespace

	void Controls::Reset() {
		sprinting = crouching = walking = false;
		lightTime = 0.f;
		jumpAge = sprintAge = quietAge = 1.f;
	}

	Controls::Turn Controls::Look(const PadState &pad, float zoom, const AimAssist::Help &help,
	                              float dt) {
		const float tilt = sqrtf(pad.rx * pad.rx + pad.ry * pad.ry);
		if (tilt <= LookDeadZone) {
			edgeTime = 0.f;
			return {0.f, 0.f};
		}
		// The whole stick has one dead zone and one curve. With one for each axis,
		// slanted movements would bend towards the axes.
		const float t = std::min((tilt - LookDeadZone) / (LookEdge - LookDeadZone), 1.f);
		// fine near the centre, where one follows somebody, and all of the speed at the edge
		const float speed = t * (0.1f + t * (0.4f + t * 0.5f));
		const float x = Straighten(pad.rx / tilt), y = Straighten(pad.ry / tilt);

		const bool aiming = zoom > 1.01f;
		edgeTime = t >= 1.f && !aiming ? std::min(edgeTime + dt, BoostTime) : 0.f;

		const float scale = SpeedFactor(aiming ? settings.aimSpeed : settings.lookSpeed) *
		                    (aiming ? AimingSpeed : 1.f) / zoom;
		// What keeps up with an enemy stays, and what is faster gets slower. So the result is
		// never faster than the stick, nor in another direction.
		auto assisted = [&](float wanted, float enemy) {
			const float along = wanted * enemy > 0.f ? std::min(fabsf(enemy), fabsf(wanted)) : 0.f;
			const float all = along + (fabsf(wanted) - along) * (1.f - help.slower);
			return (wanted < 0.f ? -all : all) * dt;
		};
		Turn turn;
		turn.yaw =
		  assisted(x * (speed * YawSpeed + edgeTime / BoostTime * YawBoost) * scale, help.yaw);
		turn.pitch =
		  assisted(y * speed * PitchSpeed * (settings.invertLook ? -scale : scale), help.pitch);
		return turn;
	}

	PlayerInput Controls::Move(const PadState &pad, uint32_t pressed, bool key, Player &player,
	                           float dt) {
		PlayerInput input;

		const float tilt = sqrtf(pad.lx * pad.lx + pad.ly * pad.ly);
		quietAge = key ? 0.f : quietAge + dt;
		if (tilt > MoveDeadZone) {
			// eight directions of 45 degrees each, whatever the tilt
			const float side = 0.3827f * tilt;
			input.moveForward = pad.ly < -side;
			input.moveBackward = pad.ly > side;
			input.moveLeft = pad.lx < -side;
			input.moveRight = pad.lx > side;
			// a light push walks quietly
			lightTime = tilt < (walking ? 0.7f : 0.6f) ? lightTime + dt : 0.f;
			if (lightTime == 0.f) {
				walking = false;
			} else if (!walking && lightTime >= LightTime && quietAge >= QuietAgainTime) {
				walking = true;
				quietAge = 0.f;
			}
		} else {
			lightTime = 0.f;
			// who stops for a moment and goes on has not stopped being quiet
			walking = walking && quietAge < QuietAgainTime;
		}

		// L3 pressed just before walking still counts
		sprintAge = (pressed & ButtonL3) && !input.moveForward ? 0.f : sprintAge + dt;
		if (input.moveForward && ((pressed & ButtonL3) || sprintAge < SprintMemory)) {
			sprinting = !sprinting;
			sprintAge = SprintMemory;
		}
		if (!input.moveForward || (pressed & (ButtonR2 | ButtonL2)))
			sprinting = false;
		if (sprinting) {
			walking = false;
			lightTime = 0.f;
		}

		if (settings.holdToCrouch)
			crouching = (pad.buttons & ButtonCircle) != 0;
		else if (pressed & ButtonCircle)
			crouching = !crouching;
		if (crouching && (pressed & ButtonCircle))
			sprinting = false;
		if (!settings.holdToCrouch && (sprinting || (pressed & ButtonCross)))
			crouching = false;

		// a jump pressed just before landing still counts
		jumpAge = (pressed & ButtonCross) ? 0.f : jumpAge + dt;
		input.jump = ((pad.buttons & ButtonCross) || jumpAge < JumpMemory) &&
		             player.IsOnGroundOrWade();

		input.crouch = crouching;
		const spades::Vector3 v = player.GetVelocity();
		input.sprint = sprinting && !key && sqrtf(v.x * v.x + v.y * v.y) >= 0.1f;
		input.sneak = key || (walking && !sprinting);
		return input;
	}
} // namespace ps2
