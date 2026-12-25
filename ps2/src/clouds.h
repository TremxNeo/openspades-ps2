// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <vector>

#include <Core/Math.h>

#include "camera.h"
#include "gfx.h"
#include "model.h"

namespace ps2 {
	/**
	 * Clouds made of large blocks, high above the map. They drift with the wind, and fade into
	 * the colour of the sky far away. VU1 draws them like models; the faces only change when
	 * the eye or the wind has gone from one block to the next.
	 */
	class Clouds {
	public:
		Clouds();

		void Update(float dt) { drift += dt * Wind; }
		void Draw(ModelRenderer &renderer, const Camera &cam, spades::IntVector3 skyColor);
		/** Whether one is between a place and the sun. */
		bool HidesSun(spades::Vector3 eye) const;

		int CountFaces() const;

	private:
		enum {
			/** After so many blocks the pattern starts again. */
			PatternSize = 64,
			/** How many blocks one sees to each side, and how many are drawn at once. */
			Reach = 20,
			PatchSize = 5,
			NumPatches = Reach * 2 / PatchSize
		};
		/** Blocks of the map for one of the clouds, along the ground and upwards. */
		static constexpr float BlockSize = 20.f, BlockHeight = 4.f;
		/** z of the highest one, and how fast they go. */
		static constexpr float TopZ = -36.f, Wind = 1.4f;

		/** 0 if there is none, 1 for a thin one, 2 for a thick one. */
		uint8_t pattern[PatternSize * PatternSize];
		int At(int x, int y) const {
			return pattern[(y & (PatternSize - 1)) * PatternSize + (x & (PatternSize - 1))];
		}
		float drift = 0.f;

		/** What DMA can take. */
		struct alignas(16) Four {
			ModelFace faces[4];
		};
		/** The GS may still be reading the last ones when new ones are made. */
		struct Shape {
			std::vector<Four> fours;
			/** By patch and axis. */
			int first[NumPatches * NumPatches][3 + 1];
			int x, y;
			spades::IntVector3 skyColor;
		} shapes[2];
		int current = -1;
		/** Pictures since then. */
		int age = 0;

		void Make(Shape &shape) const;
	};
} // namespace ps2
