// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Core/Math.h>

namespace ps2 {
	/**
	 * Size of the picture everything is laid out in. This is what the TV gets in
	 * both video modes, and pixels are square on a 4:3 screen (within 5 %).
	 */
	constexpr float ViewW = 640.f;
	constexpr float ViewH = 448.f;

	/** A perspective camera without roll. World z grows downwards. */
	struct Camera {
		float x = 0.f, y = 0.f, z = 0.f;
		float yaw = 0.f;
		float cosYaw = 1.f, sinYaw = 0.f;
		/** Positive pitch looks down. */
		float cosPitch = 1.f, sinPitch = 0.f;
		/** Tangent of half the field of view. */
		float tanX = 1.f, tanY = 0.75f;

		/**
		 * `tanY` is the tangent of half the vertical field of view, and `aspect` how
		 * much wider than high the screen is.
		 */
		static Camera Look(spades::Vector3 eye, spades::Vector3 front, float tanY,
		                   float aspect);

		/** World point to camera space: x = right, y = down, z = forward. */
		spades::Vector3 ToView(spades::Vector3 p) const;
		/** The same for a direction. */
		spades::Vector3 Turn(spades::Vector3 d) const;
		/** Camera space to picture. `v.z` must be positive. */
		void ViewToScreen(spades::Vector3 v, float &sx, float &sy) const;
	};
} // namespace ps2
