// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "ui.h"

#include <cmath>

#include "assets.h"

namespace ps2 {
	float TextWidth(const char *text) {
		float width = 0.f;
		for (; *text; text++)
			if (*text >= ' ' && *text <= '~')
				width += TextGlyphs[*text - ' '].advance;
		return width;
	}

	float DrawText(Gfx &gfx, float x, float y, const char *text, uint32_t color) {
		const float start = x;
		x = floorf(x);
		y = floorf(y);
		for (; *text; text++) {
			if (*text < ' ' || *text > '~')
				continue;
			const GlyphRect &g = TextGlyphs[*text - ' '];
			if (g.w)
				gfx.Image(x - 1.f, y, g.w, g.h, g.x, g.y, g.w, g.h, color);
			x += g.advance;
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
			out.pop_back();
		return out + "...";
	}

	std::string PlainText(const std::string &text) {
		// U+00C0 to U+00FF
		static const char letters[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
		std::string out;
		for (std::size_t i = 0; i < text.size(); i++) {
			const unsigned char c = static_cast<unsigned char>(text[i]);
			if (c < 0x80) {
				out += static_cast<char>(c);
			} else if (c >= 0xc0) {
				const unsigned char next =
				  i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
				out += c == 0xc3 && next >= 0x80 && next < 0xc0 ? letters[next - 0x80] : '?';
			}
			// 0x80 to 0xbf only continue a letter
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
