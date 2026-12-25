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
		constexpr float YawBoost = 2.f, BoostTime = 0.3f;

		constexpr float JumpMemory = 0.12f;
		constexpr float RepeatDelay = 0.35f, RepeatInterval = 0.09f;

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
		jumpAge = 1.f;
	}

	uint32_t Controls::Repeat(const PadState &pad, uint32_t pressed, float dt) {
		const uint32_t dpad = ButtonLeft | ButtonRight | ButtonUp | ButtonDown;
		if ((pressed & dpad) || !(pad.buttons & dpad)) {
			repeatTime = 0.f;
			return pressed & dpad;
		}
		repeatTime += dt;
		if (repeatTime < RepeatDelay)
			return 0;
		repeatTime -= RepeatInterval;
		return pad.buttons & dpad;
	}

	Controls::Turn Controls::Look(const PadState &pad, float zoom, float dt) {
		const float tilt = sqrtf(pad.rx * pad.rx + pad.ry * pad.ry);
		if (tilt <= LookDeadZone) {
			edgeTime = 0.f;
			return {0.f, 0.f};
		}
		// The whole stick has one dead zone and one curve. With one for each axis,
		// slanted movements would bend towards the axes.
		const float t = std::min((tilt - LookDeadZone) / (LookEdge - LookDeadZone), 1.f);
		const float speed = t * (0.2f + 0.8f * t);
		const float x = Straighten(pad.rx / tilt), y = Straighten(pad.ry / tilt);

		const bool aiming = zoom > 1.01f;
		edgeTime = t >= 1.f && !aiming ? std::min(edgeTime + dt, BoostTime) : 0.f;

		const float scale =
		  SpeedFactor(aiming ? settings.aimSpeed : settings.lookSpeed) / zoom * dt;
		Turn turn;
		turn.yaw = x * (speed * YawSpeed + edgeTime / BoostTime * YawBoost) * scale;
		turn.pitch = y * speed * PitchSpeed * scale;
		if (settings.invertLook)
			turn.pitch = -turn.pitch;
		return turn;
	}

	PlayerInput Controls::Move(const PadState &pad, uint32_t pressed, Player &player, float dt) {
		PlayerInput input;

		const float tilt = sqrtf(pad.lx * pad.lx + pad.ly * pad.ly);
		if (tilt > MoveDeadZone) {
			// eight directions of 45 degrees each, whatever the tilt
			const float side = 0.3827f * tilt;
			input.moveForward = pad.ly < -side;
			input.moveBackward = pad.ly > side;
			input.moveLeft = pad.lx < -side;
			input.moveRight = pad.lx > side;
			// a light push walks quietly
			walking = tilt < (walking ? 0.7f : 0.6f);
		} else {
			walking = false;
		}

		if (pressed & ButtonL3)
			sprinting = !sprinting;
		if (!input.moveForward || (pressed & (ButtonR2 | ButtonL2)))
			sprinting = false;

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
		input.sprint = sprinting && sqrtf(v.x * v.x + v.y * v.y) >= 0.1f;
		input.sneak = !sprinting && (walking || (pad.buttons & ButtonR3));
		return input;
	}
} // namespace ps2
