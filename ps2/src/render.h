// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include <Client/GameMap.h>
#include <Core/Math.h>

namespace ps2 {
	/** Internal render resolution. The GS scales it up to the TV picture. */
	constexpr int ScreenW = 320;
	constexpr int ScreenH = 224;

	/**
	 * The frame is stored column by column: pixel (x, y) is `fb[x * ScreenH + y]`.
	 * The column renderer then writes memory in order, and the GS turns the
	 * picture upright again when it draws it as a texture.
	 */
	constexpr int FrameSize = ScreenW * ScreenH;

	/** Pixel colour in GS order, the same 0x??BBGGRR layout `GameMap` uses. */
	constexpr uint32_t RGB(uint32_t r, uint32_t g, uint32_t b) {
		return 0x80000000U | (b << 16) | (g << 8) | r;
	}

	struct Camera {
		float x, y, z;
		float cosYaw, sinYaw;
		/** Looking up and down shifts the horizon; this is tan(pitch), + is down. */
		float tanPitch;

		static Camera Look(spades::Vector3 eye, spades::Vector3 front);
		float Horizon() const;
		/** World point to camera space: x = right, y = down, z = forward. */
		spades::Vector3 ToView(spades::Vector3 p) const;
		/** Camera space to pixels. `v.z` must be positive. */
		void ViewToScreen(spades::Vector3 v, float &sx, float &sy) const;
	};

	/** `topZ` is the smallest z (highest point) of any solid block on the map. */
	void RenderWorld(const spades::client::GameMap &map, const Camera &cam, int topZ,
	                 spades::IntVector3 fogColor, uint32_t *fb);
} // namespace ps2
