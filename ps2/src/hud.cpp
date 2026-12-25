// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "hud.h"

#include <cmath>
#include <cstring>

using spades::Vector3;

namespace ps2 {
	namespace {
		struct Glyph {
			char c;
			uint8_t rows[7];
		};

		const Glyph glyphs[] = {
		  {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}},
		  {'2', {14, 17, 1, 2, 4, 8, 31}},     {'3', {31, 2, 4, 2, 1, 17, 14}},
		  {'4', {2, 6, 10, 18, 31, 2, 2}},     {'5', {31, 16, 30, 1, 1, 17, 14}},
		  {'6', {6, 8, 16, 30, 17, 17, 14}},   {'7', {31, 1, 2, 4, 8, 8, 8}},
		  {'8', {14, 17, 17, 14, 17, 17, 14}}, {'9', {14, 17, 17, 15, 1, 2, 12}},
		  {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}},
		  {'C', {14, 17, 16, 16, 16, 17, 14}}, {'D', {28, 18, 17, 17, 17, 18, 28}},
		  {'E', {31, 16, 16, 30, 16, 16, 31}}, {'F', {31, 16, 16, 30, 16, 16, 16}},
		  {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
		  {'I', {14, 4, 4, 4, 4, 4, 14}},      {'J', {7, 2, 2, 2, 2, 18, 12}},
		  {'K', {17, 18, 20, 24, 20, 18, 17}}, {'L', {16, 16, 16, 16, 16, 16, 31}},
		  {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 17, 25, 21, 19, 17, 17}},
		  {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}},
		  {'Q', {14, 17, 17, 17, 21, 18, 13}}, {'R', {30, 17, 17, 30, 20, 18, 17}},
		  {'S', {15, 16, 16, 14, 1, 1, 30}},   {'T', {31, 4, 4, 4, 4, 4, 4}},
		  {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}},
		  {'W', {17, 17, 17, 21, 21, 27, 17}}, {'X', {17, 17, 10, 4, 10, 17, 17}},
		  {'Y', {17, 17, 10, 4, 4, 4, 4}},     {'Z', {31, 1, 2, 4, 8, 16, 31}},
		  {':', {0, 4, 4, 0, 4, 4, 0}},        {'.', {0, 0, 0, 0, 0, 12, 12}},
		  {'-', {0, 0, 0, 31, 0, 0, 0}},       {'/', {0, 1, 2, 4, 8, 16, 0}},
		  {'\'', {4, 4, 8, 0, 0, 0, 0}},       {'+', {0, 4, 4, 31, 4, 4, 0}},        {',', {0, 0, 0, 0, 12, 4, 8}},
		};

		const uint8_t *FindGlyph(char c) {
			if (c >= 'a' && c <= 'z')
				c = static_cast<char>(c - 'a' + 'A');
			for (const auto &g : glyphs)
				if (g.c == c)
					return g.rows;
			return nullptr;
		}
	} // namespace

	void PutPixel(uint32_t *fb, int x, int y, uint32_t color) {
		if (static_cast<unsigned>(x) < static_cast<unsigned>(ScreenW) &&
		    static_cast<unsigned>(y) < static_cast<unsigned>(ScreenH))
			fb[x * ScreenH + y] = color;
	}

	void FillRect(uint32_t *fb, int x, int y, int w, int h, uint32_t color) {
		for (int i = x; i < x + w; i++)
			for (int j = y; j < y + h; j++)
				PutPixel(fb, i, j, color);
	}

	void ShadeRect(uint32_t *fb, int x, int y, int w, int h) {
		for (int i = x; i < x + w; i++)
			for (int j = y; j < y + h; j++)
				if (i >= 0 && i < ScreenW && j >= 0 && j < ScreenH) {
					uint32_t &p = fb[i * ScreenH + j];
					p = 0x80000000U | ((p >> 2) & 0x3f3f3f);
				}
	}

	int TextWidth(const char *text) { return static_cast<int>(std::strlen(text)) * 6; }

	int DrawText(uint32_t *fb, int x, int y, const char *text, uint32_t color) {
		for (; *text; text++, x += 6) {
			const uint8_t *rows = FindGlyph(*text);
			if (!rows)
				continue;
			// drop shadow first, then the glyph
			for (int pass = 0; pass < 2; pass++) {
				const int offset = pass ? 0 : 1;
				const uint32_t c = pass ? color : RGB(0, 0, 0);
				for (int row = 0; row < 7; row++)
					for (int col = 0; col < 5; col++)
						if (rows[row] & (16 >> col))
							PutPixel(fb, x + col + offset, y + row + offset, c);
			}
		}
		return x;
	}

	void DrawWorldLine(uint32_t *fb, const Camera &cam, Vector3 a, Vector3 b, uint32_t color) {
		constexpr float Near = 0.05f;
		Vector3 va = cam.ToView(a), vb = cam.ToView(b);
		if (va.z < Near && vb.z < Near)
			return;
		if (va.z < Near)
			va = va + (vb - va) * ((Near - va.z) / (vb.z - va.z));
		if (vb.z < Near)
			vb = vb + (va - vb) * ((Near - vb.z) / (va.z - vb.z));

		float x0, y0, x1, y1;
		cam.ViewToScreen(va, x0, y0);
		cam.ViewToScreen(vb, x1, y1);

		float span = fabsf(x1 - x0) > fabsf(y1 - y0) ? fabsf(x1 - x0) : fabsf(y1 - y0);
		int steps = span > 1024.f ? 1024 : static_cast<int>(span) + 1;
		for (int i = 0; i <= steps; i++) {
			float t = static_cast<float>(i) / steps;
			float x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
			if (x >= 0.f && x < ScreenW && y >= 0.f && y < ScreenH)
				PutPixel(fb, static_cast<int>(x), static_cast<int>(y), color);
		}
	}
} // namespace ps2
