// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <memory>

#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>

#include "assets.h"
#include "atmosphere.h"
#include "settings.h"
#include "surface_map.h"
#include "world_view.h"

namespace ps2 {
	/** What is behind the main menu: `Resources/Scripts/Gui/MainScreen/MainScreenUI.as`. */
	class TitleScene {
	public:
		TitleScene(const unsigned char *vxl, std::size_t size);

		void Update(float dt);
		void Draw(Gfx &gfx, const Settings &settings);

	private:
		spades::Handle<spades::client::GameMap> map;
		std::unique_ptr<SurfaceMap> surface;
		std::unique_ptr<WorldView> view;
		Atmosphere atmosphere;
		float time = 0.f;
	};

	/** The name of the game, `width` wide. */
	void DrawLogo(Gfx &gfx, const Assets &assets, float centerX, float top, float width, bool wide);
} // namespace ps2
