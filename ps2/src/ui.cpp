// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "ui.h"

#include <cmath>

#include "assets.h"

namespace ps2 {
	namespace {
		constexpr int NumAscii = '~' - ' ' + 1;
		constexpr int NumButtons = sizeof(ButtonIcons) / sizeof(ButtonIcons[0]);
		/** Between a button and what is beside it. */
		constexpr float ButtonSpace = 1.f;

		/** Goes on behind it if a button comes next (U+E000 and so on). Null if not. */
		const SheetRect *NextButton(const char *&text) {
			const auto byte = [&](int i) { return static_cast<unsigned char>(text[i]); };
			if (byte(0) != 0xee || byte(1) != 0x80)
				return nullptr;
			const int button = byte(2) - 0x80;
			if (button < 0 || button >= NumButtons)
				return nullptr;
			text += 3;
			return &ButtonIcons[button];
		}
		static_assert(NumButtons <= 0x40, "the third byte says which one it is");

		/** The picture of the next letter, or null if the font does not have it. */
		const GlyphRect *NextGlyph(const char *&text) {
			const unsigned char c = static_cast<unsigned char>(*text++);
			if (c >= ' ' && c <= '~')
				return &TextGlyphs[c - ' '];
			// two bytes for U+00A1 to U+00FF
			const unsigned char next = static_cast<unsigned char>(*text);
			if ((c != 0xc2 && c != 0xc3) || next < 0x80 || next >= 0xc0)
				return nullptr;
			text++;
			const int code = ((c & 3) << 6) | (next & 0x3f);
			return code > 0xa0 ? &TextGlyphs[NumAscii + code - 0xa1] : nullptr;
		}
		/** Takes the last letter away, however many bytes it has. */
		void RemoveLast(std::string &text) {
			while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xc0) == 0x80)
				text.pop_back();
			if (!text.empty())
				text.pop_back();
		}
	} // namespace

	float TextWidth(const char *text) {
		float width = 0.f;
		while (*text) {
			if (const SheetRect *const button = NextButton(text))
				width += button->w + 2.f * ButtonSpace;
			else if (const GlyphRect *const g = NextGlyph(text))
				width += g->advance;
		}
		return width;
	}

	float DrawText(Gfx &gfx, float x, float y, const char *text, uint32_t color) {
		const float start = x;
		x = floorf(x);
		y = floorf(y);
		// the capital letters are between line 3 and line 15
		constexpr float Middle = 9.f;
		const uint32_t buttonColor = color & 0xffffffU ? (color & 0xff000000U) | 0x808080U : color;
		while (*text) {
			if (const SheetRect *const b = NextButton(text)) {
				gfx.Image(x + ButtonSpace, y + Middle - (b->h >> 1), b->w, b->h, b->x, b->y, b->w,
				          b->h, buttonColor);
				x += b->w + 2.f * ButtonSpace;
				continue;
			}
			const GlyphRect *const g = NextGlyph(text);
			if (!g)
				continue;
			if (g->w)
				gfx.Image(x - 1.f + g->left, y + g->top, g->w, g->h, g->x, g->y, g->w, g->h, color);
			x += g->advance;
		}
		return x - start;
	}

	void DrawTextCentered(Gfx &gfx, float centerX, float y, const char *text, uint32_t color) {
		DrawText(gfx, centerX - TextWidth(text) * 0.5f, y, text, color);
	}
	void DrawTextRight(Gfx &gfx, float right, float y, const char *text, uint32_t color) {
		DrawText(gfx, right - TextWidth(text), y, text, color);
	}

	std::string FitText(const std::string &text, float width) {
		if (TextWidth(text.c_str()) <= width)
			return text;
		std::string out = text;
		while (!out.empty() && TextWidth((out + "...").c_str()) > width)
			RemoveLast(out);
		return out + "...";
	}

	std::string PlainText(const std::string &text) {
		std::string out;
		for (std::size_t i = 0; i < text.size();) {
			const unsigned char c = static_cast<unsigned char>(text[i]);
			std::size_t length = 1;
			while (c >= 0x80 && i + length < text.size() &&
			       (static_cast<unsigned char>(text[i + length]) & 0xc0) == 0x80)
				length++;
			const std::string letter = text.substr(i, length);
			i += length;
			const char *rest = letter.c_str(), *button = rest;
			const GlyphRect *const g = c < 0x80 ? nullptr : NextGlyph(rest);
			if (c < 0x80 || (g && g->w && !*rest) || (NextButton(button) && !*button))
				out += letter;
			else if (c >= 0xc0) // 0x80 to 0xbf only continue a letter
				out += letter == "\u00a0" ? ' ' : '?';
		}
		return out;
	}

	MenuInput::Buttons MenuInput::Update(float dt, const PadState &pad) {
		constexpr float RepeatDelay = 0.35f, RepeatInterval = 0.09f;
		constexpr uint32_t Repeated =
		  ButtonLeft | ButtonRight | ButtonUp | ButtonDown | ButtonSquare;
		// the stick has to go back further than it had to be pushed
		uint32_t held = pad.buttons;
		auto axis = [&](float v, uint32_t less, uint32_t more) {
			if (v < ((previous & less) ? -0.4f : -0.6f))
				held |= less;
			if (v > ((previous & more) ? 0.4f : 0.6f))
				held |= more;
		};
		axis(pad.lx, ButtonLeft, ButtonRight);
		axis(pad.ly, ButtonUp, ButtonDown);

		Buttons out;
		out.pressed = held & ~previous;
		previous = held;
		if ((out.pressed & Repeated) || !(held & Repeated)) {
			repeatTime = 0.f;
			out.repeated = out.pressed & Repeated;
			return out;
		}
		repeatTime += dt;
		if (repeatTime >= RepeatDelay) {
			repeatTime -= RepeatInterval;
			out.repeated = held & Repeated;
		}
		return out;
	}
} // namespace ps2
