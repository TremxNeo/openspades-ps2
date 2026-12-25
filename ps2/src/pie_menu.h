// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Based on `PieMenuView` of ZeroSpades, Copyright (c) 2026 Francois ND.
#pragma once

#include <array>
#include <string>
#include <vector>

#include <Client/PieMenu.h>

#include "controls.h"
#include "gfx.h"

namespace ps2 {
	/**
	 * Things to say, in rings of six around the middle of the picture. R3 opens it, the
	 * right stick points at one of them, and letting go of R3 says it. After a tap on R3
	 * it stays open, for CROSS or another tap: one cannot hold and push a stick that is
	 * drawn on a touch screen.
	 */
	class PieMenuView {
	public:
		/** There has to be at least one pie. */
		void Open(std::vector<spades::client::Pie> pies, spades::client::PieContext context);
		void Close() { open = false; }
		bool IsOpen() const { return open; }

		/** Returns the slice to send, which is no longer there after `Open`, or null. */
		const spades::client::PieSlice *Update(float dt, const PadState &pad, uint32_t pressed);
		void Draw(Gfx &gfx, bool wide) const;

	private:
		static constexpr int NumSlices = spades::client::kPieSliceCount;

		/** A ring, with everything that it draws. */
		struct Page {
			spades::client::Pie pie;
			std::string theme;
			std::array<std::string, NumSlices> labels;
			/** The same in lines that fit into a slice, and the tooltips below the ring. */
			std::array<std::vector<std::string>, NumSlices> lines, tooltips;
		};
		std::vector<Page> pages;
		int page = 0;

		/** Where each context was left, to go on there. */
		struct Memory {
			int page = 0, count = 0;
			std::string theme;
		};
		static constexpr int NumContexts = 6;
		std::array<Memory, NumContexts> memories;
		int context = 0;

		bool open = false;
		/** The stick has pointed at something, and R3 was only tapped. */
		bool used = false, tapped = false;
		int selection = -1;
		/** Seconds since it was opened, and since the stick has pointed at something. */
		float openTime = 0.f, idleTime = 0.f;
		/** These run from 0 to 1. */
		float shown = 0.f, turned = 1.f;
		std::array<float, NumSlices> highlights{};
		/** Until somebody has seen that there are more rings. */
		bool hintNeeded = true;

		void Remember();
		void Turn(int step);
		void Point(float x, float y);
	};
} // namespace ps2
