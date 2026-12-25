// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

namespace ps2 {
	/**
	 * Where things are in VU1's memory, in units of 16 bytes. The program is made by
	 * `tools/make_vu_program.py`, which knows these numbers too.
	 */
	struct VuLayout {
		enum {
			Matrix = 0,
			Fog = 4,
			Eye = 5,
			Misc = 6,
			Tag = 7,
			ClipA = 8,
			ClipB = 9,
			ClipC = 10,
			/** Four corners for each direction. */
			Corners = 12,
			/** What distance does to a colour. */
			Table = 40,
			TableSize = 160,
			Waves = 200,
			NumWaves = 64,

			/** One buffer is filled while the program works on the other. */
			Buffers = 264,
			BufferSize = 380,
			// In a buffer. The program works on `MaxAtOnce` faces at a time, and also
			// writes up to that many before the first and after the last one.
			MaxAtOnce = 5,
			OutTag = 20,
			Header = 276,
			Input = 277,
			MaxFaces = 48
		};
	};
	static_assert(VuLayout::Buffers + 2 * VuLayout::BufferSize == 1024 &&
	                VuLayout::OutTag + 1 >= 5 * (VuLayout::MaxAtOnce - 1) &&
	                VuLayout::OutTag + 1 + 5 * (VuLayout::MaxFaces + VuLayout::MaxAtOnce - 2) <=
	                  VuLayout::Header &&
	                VuLayout::Input + 2 * VuLayout::MaxFaces <= VuLayout::BufferSize,
	              "does not fit into VU1's memory");
} // namespace ps2
