// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <vector>

#include <Client/GameMap.h>

#include "atmosphere.h"
#include "camera.h"
#include "gfx.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * Draws the map.
	 *
	 * As in `draw::SWMapRenderer`, the CPU only renders vertical planes through the
	 * eye ("lines"), because a column of blocks stays a straight run of pixels
	 * there. The lines together make a cylinder with a lid and a bottom around the
	 * eye. The GS then draws that shape as a textured mesh, which gives the true
	 * perspective picture at any pitch.
	 */
	class WorldView {
	public:
		/** Texels per line and the most lines in one picture (the texture size). */
		enum { Rows = 256, MaxLines = 1024, SegmentLines = 8 };

		WorldView();
		~WorldView();
		WorldView(const WorldView &) = delete;
		void operator=(const WorldView &) = delete;

		/**
		 * `detail` is how many lines a level view gets. More is sharper and slower.
		 * Nothing is drawn beyond `fogDistance`. Water has no waves if `waveTime` is
		 * negative.
		 */
		void Render(const spades::client::GameMap &map, const SurfaceMap &surface,
		            const Camera &cam, const Atmosphere &atmosphere,
		            spades::IntVector3 fogColor, float fogDistance, int detail, float waveTime);
		void Draw(Gfx &gfx) const;

		/** The buffer that the GS is not reading, for `Rows` x `MaxLines` pixels of any kind. */
		uint32_t *NextBuffer();

	private:
		struct LineRange {
			float lo, hi;
		};

		/**
		 * The picture lines. The GS may still be reading one frame while the next
		 * is made, so there are two.
		 */
		uint32_t *buffers[2];
		uint32_t *pixels;
		int numLines = 0;
		/** Lines in a full turn, and the index of the first rendered one. */
		int linesPerTurn = 0, firstLine = 0;
		/** Row `r` is at `(r / rowScale) + rowBase` on the unrolled cylinder. */
		float rowScale = 1.f, rowBase = 0.f;
		std::vector<WorldVertex> mesh;
		LineRange ranges[MaxLines];

		void ChooseLines(const Camera &cam, int detail);
		void BuildMesh(const Camera &cam);
	};
} // namespace ps2
