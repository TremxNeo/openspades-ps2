// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdlib>
#include <memory>

#include <Client/Player.h>
#include <Client/World.h>

#include "gfx.h"
#include "hud.h"
#include "settings.h"
#include "surface_map.h"

namespace ps2 {
	/** The whole map from above, instead of the world. */
	class MapScreen {
	public:
		bool IsOpen() const { return open; }
		void SetOpen(bool v) {
			open = v;
			filled = false;
			// it stays for a moment, because the GS may still be reading it
			framesLeft = 3;
		}
		/** Has to be called once per frame while the map is closed. */
		void Rest() {
			if (picture && --framesLeft <= 0)
				picture.reset();
		}

		void Draw(Gfx &gfx, const SurfaceMap &surface, spades::client::World &world,
		          const MapViewpoint &viewpoint, const Settings &settings);

	private:
		bool open = false;
		struct Free {
			void operator()(void *p) const { std::free(p); }
		};
		std::unique_ptr<uint32_t, Free> picture;
		bool filled = false;
		int framesLeft = 0;
	};
} // namespace ps2
