// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Client/Player.h>
#include <Client/World.h>

#include "gfx.h"
#include "settings.h"
#include "surface_map.h"
#include "world_view.h"

namespace ps2 {
	/** The whole map from above, instead of the world. */
	class MapScreen {
	public:
		bool IsOpen() const { return open; }
		void SetOpen(bool v) {
			open = v;
			buffersToFill = 2;
		}

		void Draw(Gfx &gfx, WorldView &view, const SurfaceMap &surface,
		          spades::client::World &world, spades::client::Player &player,
		          const Settings &settings);

	private:
		bool open = false;
		/** The picture borrows both of the world view's buffers. */
		int buffersToFill = 0;
	};
} // namespace ps2
