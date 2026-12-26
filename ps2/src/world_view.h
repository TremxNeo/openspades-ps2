// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <memory>
#include <vector>

#include <Client/GameMap.h>

#include "atmosphere.h"
#include "block_mesh.h"
#include "camera.h"
#include "gfx.h"
#include "grass.h"
#include "horizon.h"
#include "surface_map.h"
#include "water.h"

namespace ps2 {
	/** Finds the parts of the map that are in view, for `Gfx::Scene`. */
	class WorldView {
	public:
		WorldView(const spades::client::GameMap &map, SurfaceMap &surface)
		    : map(map), mesh(map, surface) {}

		/** Has to come first, and whenever the light on the blocks changes. */
		void SetAtmosphere(const Atmosphere &a) {
			atmosphere = &a;
			mesh.SetAtmosphere(a);
		}

		/**
		 * Nothing is drawn beyond `fogDistance`. Water has no waves if `waveTime` is
		 * negative.
		 */
		void Prepare(const Camera &cam, float fogDistance, float waveTime);
		const BlockScene &GetScene() const { return scene; }
		/** `plenty` is how much of it there is, up to 1. The time is for the wind. */
		void SetGrass(bool on, float plenty, float time);
		/** How often a part of the map was made ready so far. */
		uint32_t GetNumMade() const { return mesh.GetNumMade(); }

	private:
		const spades::client::GameMap &map;
		BlockMesh mesh;
		const Atmosphere *atmosphere = nullptr;
		BlockScene scene;
		Horizon horizon;
		WaterArea waterArea;
		/** Only while there is some. */
		std::unique_ptr<Grass> grass;
		float plenty = 1.f;
		std::vector<BlockBatch> batches, tops, water;
		std::vector<SolidVertex> nearFaces;

		void AddNearFaces(const Camera &cam);
	};
} // namespace ps2
