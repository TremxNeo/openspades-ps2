// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "controls_screen.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "button_icons.h"
#include "language.h"
#include "ui.h"

namespace ps2 {
	namespace {
		constexpr float MiddleX = ViewW * 0.5f, LineHeight = 17.f;
		constexpr uint32_t Edge = RGBA(104, 104, 112), Body = RGBA(44, 44, 50),
		                   Dark = RGBA(22, 22, 26), Light = RGBA(120, 120, 128),
		                   Pointer = RGBA(190, 190, 160, 96);

		/** Part of a line of the picture. */
		struct Span {
			float y, left, right;
		};

		/** What is closer to the way from one point to another than a radius that changes. */
		struct Limb {
			float x0, y0, r0, x1, y1, r1;
		};
		/** The left half of the controller: the round part, the handle, and the middle. */
		constexpr Limb Limbs[] = {{258, 190, 42, 258, 190, 42},
		                          {252, 204, 37, 226, 292, 21},
		                          {270, 184, 34, 320, 184, 34},
		                          {288, 226, 25, 288, 226, 25}};

		/** Its outline, made larger by `more`. The right half is the same the other way round. */
		std::vector<Span> MakeOutline(float more) {
			constexpr int Steps = 24;
			std::vector<Span> spans;
			spans.reserve(256);
			// its left and right end, for each step. One allocation, because they are slow.
			std::vector<std::pair<float, float>> parts;
			parts.reserve(Steps * 4);
			for (float y = 140.f; y < 324.f; y += 1.f) {
				const float middle = y + .5f;
				parts.clear();
				for (const Limb &l : Limbs)
					for (int i = l.x0 == l.x1 ? +Steps : 0; i <= Steps; i++) {
						const float t = i / static_cast<float>(Steps), r = l.r0 + (l.r1 - l.r0) * t + more,
						            down = middle - (l.y0 + (l.y1 - l.y0) * t);
						if (fabsf(down) >= r)
							continue;
						const float half = sqrtf(r * r - down * down), x = l.x0 + (l.x1 - l.x0) * t;
						parts.push_back({x - half, std::min(x + half, MiddleX)});
					}
				std::sort(parts.begin(), parts.end());
				for (std::size_t i = 0; i < parts.size();) {
					Span span = {y, parts[i].first, parts[i].second};
					for (i++; i < parts.size() && parts[i].first <= span.right; i++)
						span.right = std::max(span.right, parts[i].second);
					spans.push_back(span);
				}
			}
			return spans;
		}
		void DrawOutline(Gfx &gfx, const std::vector<Span> &spans, uint32_t color) {
			for (const Span &s : spans) {
				gfx.Rect(s.left, s.y, s.right - s.left, 1.f, color);
				gfx.Rect(ViewW - s.right, s.y, s.right - s.left, 1.f, color);
			}
		}

		void DrawDisc(Gfx &gfx, float x, float y, float radius, uint32_t color) {
			for (float line = floorf(y - radius); line < y + radius; line += 1.f) {
				const float down = line + .5f - y, square = radius * radius - down * down;
				if (square > 0.f)
					gfx.Rect(x - sqrtf(square), line, 2.f * sqrtf(square), 1.f, color);
			}
		}

		void DrawStick(Gfx &gfx, float x, float y) {
			DrawDisc(gfx, x, y, 20.f, Dark);
			DrawDisc(gfx, x, y, 14.f, Edge);
			DrawDisc(gfx, x, y, 11.5f, Body);
		}

		/** The signs on the four round buttons. */
		void DrawSigns(Gfx &gfx, float x, float y, float apart) {
			constexpr float R = 9.5f;
			for (int i = 0; i < 4; i++)
				DrawDisc(gfx, x + (i - 1) % 2 * apart, y + (i - 2) % 2 * apart, R, Dark);

			const uint32_t green = RGBA(70, 200, 160), red = RGBA(235, 95, 90), blue = RGBA(120, 160, 235),
			               pink = RGBA(225, 140, 200);
			// a triangle, line by line
			for (int i = 0; i < 9; i++) {
				const float half = (i + 1) * .58f, line = y - apart - 5.f + i;
				if (i == 8) {
					gfx.Rect(x - half, line, half * 2.f, 1.5f, green);
					continue;
				}
				gfx.Rect(x - half, line, 1.5f, 1.f, green);
				gfx.Rect(x + half - 1.5f, line, 1.5f, 1.f, green);
			}
			// a circle
			for (int i = 0; i < 10; i++) {
				const float down = i - 4.5f, outer = sqrtf(25.f - down * down),
				            square = 3.5f * 3.5f - down * down, inner = square > 0.f ? sqrtf(square) : 0.f;
				gfx.Rect(x + apart - outer, y - 5.f + i, outer - inner, 1.f, red);
				gfx.Rect(x + apart + inner, y - 5.f + i, outer - inner, 1.f, red);
			}
			// a cross
			for (int i = 0; i < 9; i++) {
				gfx.Rect(x - 4.5f + i - .4f, y + apart - 4.5f + i, 1.8f, 1.f, blue);
				gfx.Rect(x + 3.5f - i - .4f, y + apart - 4.5f + i, 1.8f, 1.f, blue);
			}
			// a square
			const float left = x - apart - 4.f, top = y - 4.f;
			gfx.Rect(left, top, 8.f, 1.5f, pink);
			gfx.Rect(left, top + 6.5f, 8.f, 1.5f, pink);
			gfx.Rect(left, top, 1.5f, 8.f, pink);
			gfx.Rect(left + 6.5f, top, 1.5f, 8.f, pink);
		}

		void DrawController(Gfx &gfx) {
			static const std::vector<Span> edge = MakeOutline(1.5f), body = MakeOutline(0.f);
			for (int side = -1; side <= 1; side += 2) {
				const float x = MiddleX + side * 62.f;
				// the two buttons at the front, one behind the other
				gfx.Rect(x - 24.f, 128.f, 48.f, 10.f, Edge);
				gfx.Rect(x - 23.f, 129.f, 46.f, 9.f, Dark);
				gfx.Rect(x - 28.f, 140.f, 56.f, 14.f, Edge);
				gfx.Rect(x - 27.f, 141.f, 54.f, 13.f, Dark);
			}
			DrawOutline(gfx, edge, Edge);
			DrawOutline(gfx, body, Body);

			constexpr float PadX = MiddleX - 62.f, PadY = 186.f;
			DrawDisc(gfx, PadX, PadY, 32.f, RGBA(36, 36, 41));
			DrawDisc(gfx, ViewW - PadX, PadY, 32.f, RGBA(36, 36, 41));
			for (int side = -1; side <= 1; side += 2) {
				gfx.Rect(PadX + side * 15.f - 9.f, PadY - 6.f, 18.f, 12.f, Light);
				gfx.Rect(PadX - 6.f, PadY + side * 15.f - 9.f, 12.f, 18.f, Light);
			}
			DrawSigns(gfx, ViewW - PadX, PadY, 19.f);
			DrawStick(gfx, MiddleX - 32.f, 226.f);
			DrawStick(gfx, MiddleX + 32.f, 226.f);
			gfx.Rect(MiddleX - 21.f, 183.f, 12.f, 6.f, Light);
			gfx.Rect(MiddleX + 9.f, 183.f, 12.f, 6.f, Light);
		}

		struct Label {
			float y;
			const char *button, *use;
		};
		constexpr float LeftX = 34.f, RightX = 446.f;
		constexpr Label LeftLabels[] = {{96, ICON_L2, "Place, aim, dig down"},
		                                {136, ICON_L1, "Previous item"},
		                                {166, ICON_DPAD_UP, "Map"},
		                                {186, ICON_DPAD_LEFT, "Small map size"},
		                                {206, ICON_DPAD_RIGHT, "Flashlight"},
		                                {226, ICON_DPAD_DOWN, "Block colour"},
		                                {260, ICON_LSTICK, "Move"},
		                                {278, "", "Lightly: sneak"},
		                                {298, ICON_L3, "Sprint"}};
		constexpr Label RightLabels[] = {{96, ICON_R2, "Shoot, dig, throw"},
		                                 {136, ICON_R1, "Next item"},
		                                 {166, ICON_TRIANGLE, "Spade / block"},
		                                 {186, ICON_CIRCLE, "Crouch"},
		                                 {206, ICON_CROSS, "Jump"},
		                                 {226, ICON_SQUARE, "Reload, copy"},
		                                 {243, "", "a block's colour"},
		                                 {264, ICON_RSTICK, "Look"},
		                                 {284, ICON_R3, "Quick messages"},
		                                 {301, "", "(hold it)"}};

		void DrawLabel(Gfx &gfx, float x, const Label &label) {
			// the texts begin below each other
			constexpr float TextX = 30.f;
			DrawText(gfx, x, label.y, label.button, colors::White);
			DrawText(gfx, x + TextX, label.y, Tr(label.use), colors::White);
		}

		/** From (x0, y0) sideways to x1, and then to y1. The ends have a dot. */
		void Point(Gfx &gfx, float x0, float y0, float x1, float y1) {
			gfx.Rect(std::min(x0, x1), y0 - .5f, fabsf(x1 - x0), 1.5f, Pointer);
			if (y1 != y0)
				gfx.Rect(x1 - .5f, std::min(y0, y1), 1.5f, fabsf(y1 - y0), Pointer);
			gfx.Rect(x1 - 2.f, y1 - 2.f, 4.f, 4.f, Pointer);
		}
	} // namespace

	void DrawControls(Gfx &gfx, bool wide, bool online) {
		using namespace colors;
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, MiddleX);
		gfx.Rect(20.f, 34.f, ViewW - 40.f, ViewH - 54.f, RGBA(0, 0, 0, 112));
		DrawTextCentered(gfx, MiddleX, 39.f, Tr("CONTROLS"), White);
		DrawController(gfx);

		for (const Label &label : LeftLabels)
			DrawLabel(gfx, LeftX, label);
		for (const Label &label : RightLabels)
			DrawLabel(gfx, RightX, label);
		// the front buttons, the crosses, and the sticks
		Point(gfx, 222.f, 104.f, 258.f, 133.f);
		Point(gfx, 440.f, 104.f, 382.f, 133.f);
		Point(gfx, 174.f, 144.f, 236.f, 144.f);
		Point(gfx, 440.f, 144.f, 404.f, 144.f);
		Point(gfx, 186.f, 186.f, 232.f, 186.f);
		Point(gfx, 440.f, 186.f, 412.f, 186.f);
		Point(gfx, 165.f, 270.f, 288.f, 226.f);
		Point(gfx, 440.f, 270.f, 352.f, 226.f);

		const char *const select = Tr(online ? "Scores, chat" : "This page");
		DrawTextRight(gfx, MiddleX - 8.f, 59.f, ICON_SELECT, White);
		DrawTextRight(gfx, MiddleX - 8.f, 59.f + LineHeight, select, White);
		DrawText(gfx, MiddleX + 8.f, 59.f, ICON_START, White);
		DrawText(gfx, MiddleX + 8.f, 59.f + LineHeight, Tr("Menu"), White);
		Point(gfx, MiddleX - 15.f, 95.f, MiddleX - 15.f, 186.f);
		Point(gfx, MiddleX + 15.f, 95.f, MiddleX + 15.f, 186.f);

		DrawTextCentered(gfx, MiddleX, 326.f,
		                 Tr("With a block in your hands, hold " ICON_R2 " and move to build a line."),
		                 White);
		DrawTextCentered(gfx, MiddleX, 326.f + LineHeight,
		                 Tr("Quick messages on a touch screen: tap " ICON_R3 ", " ICON_RSTICK
		                    ", then " ICON_CROSS),
		                 White);
		DrawTextCentered(gfx, MiddleX, 326.f + 2.f * LineHeight,
		                 Tr(ICON_SELECT " + " ICON_SQUARE " hide the display, for pictures and videos."),
		                 White);
		if (online)
			DrawTextCentered(gfx, MiddleX, 326.f + 3.f * LineHeight,
			                 Tr("For servers: " ICON_DPAD_DOWN " is a PC's E key, " ICON_SELECT
			                    " + " ICON_R1 " is V."),
			                 White);
	}
} // namespace ps2
