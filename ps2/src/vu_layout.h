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
			Misc = 5,
			Tag = 6,
			ClipA = 7,
			ClipB = 8,
			ClipC = 9,
			/** What distance does to a colour. */
			Table = 40,
			TableSize = 160,
			/** How much larger than a block a face is; or for water, how the waves are. */
			Kinds = 200,
			NumKinds = 64,

			/** One buffer is filled while the program works on the other. */
			Buffers = 264,
			BufferSize = 380,
			// In a buffer. The program works on `MaxAtOnce` faces at a time, and also
			// writes up to that many before the first and after the last one.
			MaxAtOnce = 5,
			OutTag = 20,
			/** The first corner of a face from its block and the number of faces, and the last corner. */
			Header = 276,
			Input = 278,
			MaxFaces = 48,
			/**
			 * For models: the matrix, the first corner and the number of faces, the last
			 * corner, light, custom colour, fog, and the tag for the GS.
			 */
			ModelHeader = 276,
			ModelHeaderSize = 10,
			ModelInput = 286,
			MaxModelFaces = 28
		};
	};
	static_assert(VuLayout::Buffers + 2 * VuLayout::BufferSize == 1024 &&
	                VuLayout::OutTag + 1 >= 5 * (VuLayout::MaxAtOnce - 1) &&
	                VuLayout::OutTag + 1 + 5 * (VuLayout::MaxFaces + VuLayout::MaxAtOnce - 2) <=
	                  VuLayout::Header &&
	                VuLayout::Input + 2 * VuLayout::MaxFaces <= VuLayout::BufferSize &&
	                VuLayout::ModelInput == VuLayout::ModelHeader + VuLayout::ModelHeaderSize &&
	                VuLayout::ModelInput + 3 * VuLayout::MaxModelFaces <= VuLayout::BufferSize &&
	                VuLayout::MaxModelFaces <= VuLayout::MaxFaces && VuLayout::MaxModelFaces % 4 == 0,
	              "does not fit into VU1's memory");
} // namespace ps2
