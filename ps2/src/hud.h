// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

#include "render.h"

namespace ps2 {
	void PutPixel(uint32_t *fb, int x, int y, uint32_t color);
	void FillRect(uint32_t *fb, int x, int y, int w, int h, uint32_t color);
	/** Darkens a rectangle so text on top of it stays readable. */
	void ShadeRect(uint32_t *fb, int x, int y, int w, int h);
	/** 5x7 font, upper case. Returns the x position after the last glyph. */
	int DrawText(uint32_t *fb, int x, int y, const char *text, uint32_t color);
	int TextWidth(const char *text);
	/** A line between two world points, clipped to the near plane. No depth test. */
	void DrawWorldLine(uint32_t *fb, const Camera &cam, spades::Vector3 a, spades::Vector3 b,
	                   uint32_t color);
} // namespace ps2
