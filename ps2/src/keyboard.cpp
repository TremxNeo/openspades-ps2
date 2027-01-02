// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "keyboard.h"

#include <algorithm>
#include <cmath>

#include "button_icons.h"
#include "language.h"

namespace ps2 {
	namespace {
		constexpr int Columns = 11, LetterRows = 4;
		constexpr const char *Keys[2][LetterRows] = {
		  {"1234567890-", "qwertyuiop'", "asdfghjkl:/", "zxcvbnm,.?!"},
		  {"!@#$%^&*()_", "QWERTYUIOP\"", "ASDFGHJKL;\\", "ZXCVBNM<>+="}};
		/** Below the letters. */
		enum { KeyShift, KeySpace, KeyDelete, KeyDone, NumWideKeys };
		constexpr const char *WideKeys[NumWideKeys] = {"Shift", "Space", "Delete", "Done"};

		constexpr int PhraseRows = 7;

		constexpr float KeyW = 40.f, KeyH = 30.f, Width = Columns * KeyW + 24.f;
		constexpr float Left = (ViewW - Width) * 0.5f, Height = 262.f, Top = ViewH - Height - 26.f;
	} // namespace

	void Keyboard::Open(const std::string &newTitle, const std::string &newText,
	                    std::size_t newLongest, std::vector<std::string> newOptions, int newOption,
	                    const char *const *newPhrases, int newNumPhrases) {
		open = true;
		title = newTitle;
		text = newText;
		longest = newLongest;
		options = std::move(newOptions);
		option = newOption;
		phrases = newPhrases;
		numPhrases = newNumPhrases;
		row = 1;
		column = 0;
		phrase = 0;
		shift = choosing = false;
	}

	void Keyboard::Type(char c) {
		if (text.size() < longest)
			text += c;
		shift = false;
	}

	Keyboard::Result Keyboard::Update(float dt, const MenuInput::Buttons &buttons) {
		if (!open)
			return Result::None;
		time += dt;
		const uint32_t pressed = buttons.pressed, repeated = buttons.repeated;
		auto finish = [&](Result result) {
			open = false;
			return result;
		};

		if ((pressed & ButtonL1) && !options.empty())
			option = (option + 1) % static_cast<int>(options.size());
		if ((pressed & ButtonSelect) && numPhrases)
			choosing = !choosing;
		if (choosing) {
			if (repeated & ButtonUp)
				phrase = (phrase + numPhrases - 1) % numPhrases;
			if (repeated & ButtonDown)
				phrase = (phrase + 1) % numPhrases;
			// they are in two columns
			if (repeated & (ButtonLeft | ButtonRight)) {
				const int other = phrase + (phrase < PhraseRows ? PhraseRows : -PhraseRows);
				phrase = std::min(other, numPhrases - 1);
			}
			if (pressed & ButtonCircle)
				choosing = false;
			if (pressed & (ButtonCross | ButtonStart)) {
				text = phrases[phrase];
				return finish(Result::Done);
			}
			return Result::None;
		}

		if (pressed & ButtonCircle)
			return finish(Result::Cancelled);
		if (pressed & ButtonStart)
			return finish(Result::Done);
		if (pressed & ButtonR1)
			shift = !shift;
		if ((repeated & ButtonSquare) && !text.empty())
			text.pop_back();
		if (pressed & ButtonTriangle)
			Type(' ');

		// the wide keys take the place of a few letters each
		auto wideKey = [&] { return std::min(column * NumWideKeys / Columns, NumWideKeys - 1); };
		if (repeated & ButtonUp)
			row = (row + LetterRows) % (LetterRows + 1);
		if (repeated & ButtonDown)
			row = (row + 1) % (LetterRows + 1);
		const int step = (repeated & ButtonRight) ? 1 : (repeated & ButtonLeft) ? -1 : 0;
		if (row < LetterRows) {
			column = (column + step + Columns) % Columns;
		} else if (step) {
			const int key = (wideKey() + step + NumWideKeys) % NumWideKeys;
			column = (key * 2 + 1) * Columns / (NumWideKeys * 2);
		}
		if (pressed & ButtonCross) {
			if (row < LetterRows) {
				Type(Keys[shift][row][column]);
			} else {
				switch (wideKey()) {
					case KeyShift: shift = !shift; break;
					case KeySpace: Type(' '); break;
					case KeyDelete:
						if (!text.empty())
							text.pop_back();
						break;
					case KeyDone: return finish(Result::Done);
				}
			}
		}
		return Result::None;
	}

	void Keyboard::Draw(Gfx &gfx, bool wide) const {
		using namespace colors;
		if (!open)
			return;
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, ViewW * 0.5f);
		gfx.Rect(Left, Top, Width, Height, RGBA(0, 0, 0, 112));

		float y = Top + 8.f;
		const float x = Left + 12.f, right = Left + Width - 12.f;
		DrawText(gfx, x, y, title.c_str(), Grey);
		if (!options.empty())
			DrawTextRight(gfx, right, y, (ICON_L1 " " + options[option]).c_str(), Yellow);
		y += 22.f;
		gfx.Rect(x, y, right - x, 24.f, RGBA(24, 24, 24, 0x80));
		// the end of the text is what matters
		std::string shown = text;
		while (!shown.empty() && TextWidth(shown.c_str()) > right - x - 20.f)
			shown.erase(0, 1);
		const float end = x + 6.f + DrawText(gfx, x + 6.f, y + 3.f, shown.c_str(), White);
		if (fmodf(time, 1.f) < 0.6f)
			gfx.Rect(end + 1.f, y + 4.f, 2.f, 16.f, White);
		y += 32.f;

		if (choosing) {
			const float columnWidth = (right - x) * 0.5f, rowHeight = 21.f;
			for (int i = 0; i < numPhrases; i++) {
				const float left = x + i / PhraseRows * columnWidth,
				            top = y + i % PhraseRows * rowHeight;
				if (i == phrase)
					gfx.Rect(left, top - 1.f, columnWidth, rowHeight, Selected);
				DrawText(gfx, left + 8.f, top, phrases[i], i == phrase ? Yellow : White);
			}
			DrawText(gfx, x, Top + Height - 24.f,
			         Tr(ICON_CROSS " say it   " ICON_SELECT " type instead"), Grey);
			return;
		}

		for (int j = 0; j < LetterRows; j++) {
			for (int i = 0; i < Columns; i++) {
				const char key[2] = {Keys[shift][j][i], 0};
				const bool selected = j == row && i == column;
				gfx.Rect(x + i * KeyW + 1.f, y + 1.f, KeyW - 2.f, KeyH - 2.f,
				         selected ? RGBA(128, 128, 64, 64) : RGBA(64, 64, 64, 48));
				DrawTextCentered(gfx, x + (i + 0.5f) * KeyW, y + 5.f, key, White);
			}
			y += KeyH;
		}
		const float wideW = Columns * KeyW / NumWideKeys;
		const int selected =
		  row == LetterRows ? std::min(column * NumWideKeys / Columns, NumWideKeys - 1) : -1;
		for (int i = 0; i < NumWideKeys; i++) {
			gfx.Rect(x + i * wideW + 1.f, y + 1.f, wideW - 2.f, KeyH - 2.f,
			         i == selected            ? RGBA(128, 128, 64, 64)
			         : i == KeyShift && shift ? RGBA(96, 96, 96, 64)
			                                  : RGBA(64, 64, 64, 48));
			DrawTextCentered(gfx, x + (i + 0.5f) * wideW, y + 5.f, Tr(WideKeys[i]), White);
		}
		y += KeyH + 6.f;
		DrawText(gfx, x, y,
		         Tr(numPhrases ? ICON_SQUARE " delete   " ICON_R1 " shift   " ICON_SELECT
		                                 " phrases   " ICON_START " done"
		                       : ICON_SQUARE " delete   " ICON_TRIANGLE " space   " ICON_R1
		                                    " shift   " ICON_START " done"),
		         Grey);
	}
} // namespace ps2
