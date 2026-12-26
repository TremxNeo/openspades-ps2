// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include <Client/Player.h>

#include "aim_assist.h"
#include "settings.h"

namespace ps2 {
	/** The same bits as in libpad. */
	enum Button : uint32_t {
		ButtonSelect = 1 << 0,
		ButtonL3 = 1 << 1,
		ButtonR3 = 1 << 2,
		ButtonStart = 1 << 3,
		ButtonUp = 1 << 4,
		ButtonRight = 1 << 5,
		ButtonDown = 1 << 6,
		ButtonLeft = 1 << 7,
		ButtonL2 = 1 << 8,
		ButtonR2 = 1 << 9,
		ButtonL1 = 1 << 10,
		ButtonR1 = 1 << 11,
		ButtonTriangle = 1 << 12,
		ButtonCircle = 1 << 13,
		ButtonCross = 1 << 14,
		ButtonSquare = 1 << 15,
	};

	/** A DualShock 2 as the game sees it. Sticks run -1..1, +y is down. */
	struct PadState {
		uint32_t buttons = 0;
		float lx = 0.f, ly = 0.f, rx = 0.f, ry = 0.f;
		bool connected = true;
	};

	/** Turns what the controller reports into turning and walking. */
	class Controls {
	public:
		explicit Controls(const Settings &settings) : settings(settings) {}

		/** Forgets that the player was sprinting or crouching. */
		void Reset();

		struct Turn {
			float yaw, pitch;
		};
		/** `zoom` is above 1 while aiming with a gun. */
		Turn Look(const PadState &pad, float zoom, const AimAssist::Help &help, float dt);

		/** `key` is the V key of a PC, which some servers wait for. */
		spades::client::PlayerInput Move(const PadState &pad, uint32_t pressed, bool key,
		                                 spades::client::Player &player, float dt);

	private:
		const Settings &settings;
		/** How long the right stick has been pushed all the way, in seconds. */
		float edgeTime = 0.f;
		bool sprinting = false, crouching = false, walking = false;
		/** How long the left stick has been pushed lightly, and since walking quietly began. */
		float lightTime = 0.f, quietAge = 1.f;
		/** Time since the jump button was pressed, and since L3 was before walking. */
		float jumpAge = 1.f, sprintAge = 1.f;
	};
} // namespace ps2
