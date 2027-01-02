// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Based on `PieMenuView` of ZeroSpades, Copyright (c) 2026 Francois ND.

#include "pie_menu.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <Core/Math.h>

#include "assets.h"
#include "button_icons.h"
#include "language.h"
#include "ui.h"

using spades::client::Pie;
using spades::client::PieContext;
using spades::client::PieSlice;

namespace ps2 {
	namespace {
		// ZeroSpades' sizes, but a TV has fewer lines
		constexpr float RingInner = 64.f, RingOuter = 150.f, LabelRadius = 108.f,
		                HighlightReach = 8.f;
		constexpr float LabelWidth = 86.f, TooltipWidth = 440.f;
		constexpr float LineHeight = 17.f, TextTop = 2.f;
		constexpr float Pi = static_cast<float>(M_PI);
		constexpr float CenterX = ViewW * .5f, CenterY = ViewH * .5f;

		uint32_t Shade(spades::Vector3 color, float opacity) {
			return RGBA(static_cast<uint32_t>(color.x * 128.f), static_cast<uint32_t>(color.y * 128.f),
			            static_cast<uint32_t>(color.z * 128.f),
			            static_cast<uint32_t>(std::max(0.f, std::min(opacity, 1.f)) * 128.f));
		}

		/** A part of a ring. Angles run clockwise from the top. */
		void DrawArc(Gfx &gfx, float inner, float outer, float from, float to, const SheetRect &r,
		             uint32_t color) {
			const int steps = std::max(static_cast<int>(ceilf((to - from) / (Pi / 18.f))), 1);
			float xy[8];
			for (int i = 0; i <= steps; i++) {
				const float angle = from + (to - from) * i / steps, s = sinf(angle), c = -cosf(angle);
				xy[2] = CenterX + s * outer;
				xy[3] = CenterY + c * outer;
				xy[6] = CenterX + s * inner;
				xy[7] = CenterY + c * inner;
				if (i)
					gfx.ImageQuad(xy, r.x + 1.f, r.y, r.w - 2.f, r.h, color, false);
				xy[0] = xy[2];
				xy[1] = xy[3];
				xy[4] = xy[6];
				xy[5] = xy[7];
			}
		}
		/** The same, but one pixel wide, with soft edges. */
		void DrawArcLine(Gfx &gfx, float radius, float from, float to, uint32_t color) {
			DrawArc(gfx, radius - 1.2f, radius + 1.2f, from, to, LineRect, color);
		}
		constexpr SheetRect Plain = {WhiteRect.x, static_cast<short>(WhiteRect.y + 1), WhiteRect.w, 2};

		void DrawLabel(Gfx &gfx, float y, float x, const std::string &text, uint32_t color,
		               uint32_t shadow) {
			x -= TextWidth(text.c_str()) * .5f;
			DrawText(gfx, x + 1.f, y - TextTop + 1.f, text.c_str(), shadow);
			DrawText(gfx, x, y - TextTop, text.c_str(), color);
		}

		/** What is a command, and what points somewhere, has a colour of its own. */
		spades::Vector3 ColorOf(const PieSlice &slice) {
			const std::string &t = slice.text;
			if (t.compare(0, 10, "/pingmark ") == 0)
				return spades::MakeVector3(1.f, .78f, .3f);
			if (t.compare(0, 1, "/") == 0 && t.compare(0, 4, "/pm ") != 0)
				return spades::MakeVector3(.5f, .78f, 1.f);
			return spades::MakeVector3(1.f, 1.f, 1.f);
		}

		/** Only what the font has. What is sent stays as it came. */
		std::string ToShow(const std::string &text) {
			std::string out;
			for (char c : PlainText(text))
				if (static_cast<unsigned char>(c) >= ' ' && c != 0x7f)
					out += c;
				else if (c == '\n' || c == '\r' || c == '\t')
					out += ' ';
			while (!out.empty() && out.back() == ' ')
				out.pop_back();
			return out.substr(std::min(out.find_first_not_of(' '), out.size()));
		}

		/** One line, or two of about the same length. */
		std::vector<std::string> ToLines(const std::string &text, float width) {
			if (text.empty())
				return {};
			if (TextWidth(text.c_str()) <= width)
				return {text};
			std::size_t best = std::string::npos;
			float least = 1e9f;
			for (std::size_t i = text.find(' '); i != std::string::npos; i = text.find(' ', i + 1)) {
				const float w = std::max(TextWidth(text.substr(0, i).c_str()),
				                         TextWidth(text.substr(i + 1).c_str()));
				if (w < least) {
					least = w;
					best = i;
				}
			}
			if (best == std::string::npos)
				return {FitText(text, width)};
			return {FitText(text.substr(0, best), width), FitText(text.substr(best + 1), width)};
		}
	} // namespace

	void PieMenuView::Open(std::vector<Pie> pies, PieContext newContext) {
		pages.clear();
		pages.reserve(pies.size());
		for (Pie &pie : pies) {
			Page p;
			p.theme = FitText(ToShow(pie.theme), RingInner * 2.f - 12.f);
			for (int i = 0; i < NumSlices; i++) {
				// something has to show that there is a slice which sends something
				const PieSlice &slice = pie.slices[i];
				std::string &label = p.labels[i];
				label = ToShow(slice.label);
				if (label.empty())
					label = ToShow(slice.text);
				if (label.empty() && !slice.IsBlank())
					label = "?";
				p.lines[i] = ToLines(label, LabelWidth);
				p.tooltips[i] = ToLines(ToShow(slice.tooltip), TooltipWidth);
			}
			p.pie = std::move(pie);
			pages.push_back(std::move(p));
		}

		context = 0;
		while (context < NumContexts - 1 && newContext != (1 << context))
			context++;
		const Memory &memory = memories[context];
		const int count = static_cast<int>(pages.size());
		page = 0;
		if (memory.count == count) {
			page = std::min(memory.page, count - 1);
		} else {
			for (int i = 0; i < count && !memory.theme.empty(); i++)
				if (pages[i].pie.theme == memory.theme) {
					page = i;
					break;
				}
		}
		Remember();

		open = true;
		used = tapped = false;
		selection = -1;
		openTime = idleTime = shown = 0.f;
		turned = 1.f;
		highlights.fill(0.f);
	}

	void PieMenuView::Remember() {
		memories[context] = {page, static_cast<int>(pages.size()), pages[page].pie.theme};
	}

	void PieMenuView::Turn(int step) {
		const int count = static_cast<int>(pages.size());
		if (count < 2)
			return;
		page = (page + step + count) % count;
		Remember();
		turned = 0.f;
		hintNeeded = false;
		if (selection >= 0 && pages[page].pie.slices[selection].IsBlank())
			selection = -1;
	}

	void PieMenuView::Point(float x, float y) {
		const float angle = atan2f(x, -y) / (Pi * 2.f / NumSlices);
		const int i = (static_cast<int>(floorf(angle + .5f)) + NumSlices) % NumSlices;
		selection = pages[page].pie.slices[i].IsBlank() ? -1 : i;
	}

	const PieSlice *PieMenuView::Update(float dt, const PadState &pad, uint32_t pressed) {
		if (!open)
			return nullptr;
		openTime += dt;
		if (pressed & (ButtonR1 | ButtonL1))
			Turn((pressed & ButtonR1) ? 1 : -1);

		// The stick springs back before the button does, so what it has pointed at stays for a
		// moment. After that, letting go says nothing.
		constexpr float Far = .5f, Remembered = .25f, TapTime = .3f;
		if (pad.rx * pad.rx + pad.ry * pad.ry > Far * Far) {
			Point(pad.rx, pad.ry);
			used = true;
			idleTime = 0.f;
		} else {
			idleTime += dt;
			if (!tapped && idleTime > Remembered)
				selection = -1;
		}

		bool done = false;
		if (tapped) {
			done = (pressed & (ButtonR3 | ButtonCross)) != 0;
		} else if (!(pad.buttons & ButtonR3)) {
			tapped = !used && openTime < TapTime;
			done = !tapped;
		}
		if (pressed & ButtonCircle) {
			done = true;
			selection = -1;
		}

		shown = std::min(shown + dt / .12f, 1.f);
		turned = std::min(turned + dt / .1f, 1.f);
		for (int i = 0; i < NumSlices; i++)
			highlights[i] = i == selection ? std::min(highlights[i] + dt / .1f, 1.f)
			                               : std::max(highlights[i] - dt / .15f, 0.f);

		if (!done)
			return nullptr;
		open = false;
		return selection >= 0 ? &pages[page].pie.slices[selection] : nullptr;
	}

	void PieMenuView::Draw(Gfx &gfx, bool wide) const {
		if (!open)
			return;
		const Page &p = pages[page];
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, CenterX);
		const float opacity = 1.f - (1.f - shown) * (1.f - shown), scale = .85f + .15f * opacity;
		const float inner = RingInner * scale, outer = RingOuter * scale;
		const float textOpacity = opacity * (1.f - (1.f - turned) * (1.f - turned));
		const spades::Vector3 white = spades::MakeVector3(1.f, 1.f, 1.f),
		                      black = spades::MakeVector3(0.f, 0.f, 0.f);

		constexpr float Slice = Pi * 2.f / NumSlices, Gap = .01f;
		DrawArc(gfx, 0.f, inner, 0.f, Pi * 2.f, Plain, Shade(black, .5f * opacity));
		DrawArcLine(gfx, inner, 0.f, Pi * 2.f, Shade(white, .4f * opacity));
		for (int i = 0; i < NumSlices; i++) {
			const PieSlice &slice = p.pie.slices[i];
			const float h = highlights[i], reach = outer + HighlightReach * h;
			const float from = (i - .5f) * Slice + Gap, to = (i + .5f) * Slice - Gap;
			// dark, and the slice's colour when it is chosen
			spades::Vector3 color = ColorOf(slice) * (.12f + .78f * h);
			DrawArc(gfx, inner + 1.f, reach, from, to, Plain,
			        Shade(color, (slice.IsBlank() ? .4f : .58f + .27f * h) * opacity));
			DrawArcLine(gfx, reach, from, to, Shade(white, .5f * opacity));
		}

		for (int i = 0; i < NumSlices; i++) {
			const std::vector<std::string> &lines = p.lines[i];
			const float h = highlights[i], angle = i * Slice;
			const float x = CenterX + sinf(angle) * LabelRadius * scale;
			float y = CenterY - cosf(angle) * LabelRadius * scale - LineHeight * .5f * lines.size();
			// dark on the bright slice
			const spades::Vector3 color = ColorOf(p.pie.slices[i]) * (1.f - .92f * h);
			for (const std::string &line : lines) {
				DrawLabel(gfx, y, x, line, Shade(color, textOpacity),
				          Shade(black, .6f * (1.f - h) * textOpacity));
				y += LineHeight;
			}
		}

		float y = CenterY - LineHeight * .5f;
		if (selection >= 0) {
			const auto lines = ToLines(p.labels[selection], inner * 2.f - 10.f);
			y = CenterY - LineHeight * .5f * lines.size();
			for (const std::string &line : lines) {
				DrawLabel(gfx, y, CenterX, line, Shade(white, highlights[selection] * textOpacity),
				          Shade(black, .7f * highlights[selection] * textOpacity));
				y += LineHeight;
			}
		} else {
			DrawLabel(gfx, y, CenterX, p.theme, Shade(white, .7f * textOpacity),
			          Shade(black, .6f * textOpacity));
		}

		const int count = static_cast<int>(pages.size());
		y = CenterY + outer + HighlightReach + 6.f;
		if (count > 1) {
			constexpr float Spacing = 13.f;
			for (int i = 0; i < count; i++) {
				const float size = i == page ? 6.f : 4.f;
				gfx.Rect(floorf(CenterX + (i - (count - 1) * .5f) * Spacing - size * .5f),
				         floorf(y + 3.f - size * .5f), size, size,
				         Shade(white, (i == page ? .9f : .4f) * opacity));
			}
			y += 12.f;
		}
		if (selection >= 0 && !p.tooltips[selection].empty()) {
			for (const std::string &line : p.tooltips[selection]) {
				DrawLabel(gfx, y, CenterX, line, Shade(white, .9f * textOpacity),
				          Shade(black, .7f * textOpacity));
				y += LineHeight;
			}
		} else if (tapped || (count > 1 && hintNeeded)) {
			const char *const hint = !tapped      ? ICON_L1 ICON_R1 " more"
			                         : count > 1 ? ICON_CROSS " say it   " ICON_CIRCLE
			                                                  " close   " ICON_L1 ICON_R1 " more"
			                                     : ICON_CROSS " say it   " ICON_CIRCLE " close";
			DrawLabel(gfx, y, CenterX, Tr(hint), Shade(white, .8f * opacity), Shade(black, .7f * opacity));
		}
	}
} // namespace ps2
