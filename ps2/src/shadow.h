// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <vector>

#include <Core/Math.h>

#include "atmosphere.h"
#include "camera.h"
#include "model.h"
#include "surface_map.h"

namespace ps2 {
	/**
	 * The shadow of a player on the map. Sun rays go one block down for each block towards
	 * +y, so along a ray, x and y - z stay the same. Seen like that, from the sun, every
	 * part of a player is a flat shape, and every block that one can see is a square:
	 * its top or its side towards the sun. The parts are drawn into a small picture with
	 * those squares as its grid, and each of them goes to where it is on the map.
	 */
	class Shadow {
	public:
		/**
		 * For something not more than two blocks to any side of `eye`, or three down.
		 * `distance` is how far away one sees it from.
		 */
		Shadow(const SurfaceMap &surface, spades::Vector3 eye, float distance);

		/** `matrix` places the model in the world. */
		void Add(const Model &model, const spades::Matrix4 &matrix);
		void Draw(ModelRenderer &renderer, const Camera &cam, const Atmosphere &atmosphere) const;

		/** No shadows from this far away on. */
		static constexpr float MaxDistance = 64.f;

	private:
		enum { Pixels = 12, Width = 5, Height = 7, NumRows = Height * Pixels };

		const SurfaceMap &surface;
		spades::Vector3 eye;
		float distance;
		std::size_t partsPerModel;
		/** The first square. */
		int x0, ray0;
		uint64_t rows[NumRows] = {};

		/** Where a line crosses the rows, in pixels. */
		struct Line {
			float start, slope;
			/** For four rows. */
			float step, unused;
		};
		/** What is between the lines. More rows than `end` says can change, up to a multiple of 4. */
		static void Fill(const Line (&left)[3], const Line (&right)[3], uint64_t *row,
		                 const uint64_t *end);

		/** A box, as the sun sees it: its first corner, and its edges, in pixels. */
		void Add(float u0, float t0, float (&u)[3], float (&t)[3]);
	};
} // namespace ps2
