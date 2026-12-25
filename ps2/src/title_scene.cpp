// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "title_scene.h"

#include <algorithm>
#include <cmath>

#include <Core/MemoryStream.h>

#include "tint.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::client::GameMap;

namespace ps2 {
	namespace {
		constexpr float FogDistance = 128.f, WaterZ = 63.f, EyeZ = 12.f;
	}

	TitleScene::TitleScene(const unsigned char *vxl, std::size_t size) {
		spades::MemoryStream stream(reinterpret_cast<const char *>(vxl), size);
		map = spades::Handle<GameMap>{GameMap::Load(&stream), false};
		TintGreyMap(*map);
		surface.reset(new SurfaceMap(*map, IntVector3::Make(128, 200, 220)));
		surface->SetSunlight(true);
		view.reset(new WorldView(*map, *surface));
		const Atmosphere::Style style;
		atmosphere.Set(style, IntVector3::Make(26, 26, 26), FogDistance);
		atmosphere.SetWater(style, FogDistance, WaterZ - EyeZ);
		view->SetAtmosphere(atmosphere);
	}

	void TitleScene::Update(float dt) { time += dt; }

	void TitleScene::Draw(Gfx &gfx, const Settings &settings) {
		const float x = 512.f - fmodf(time, 512.f);
		const Camera cam = Camera::Look(MakeVector3(x, 256.f, EyeZ), MakeVector3(.1f, 1.f, .5f).Normalize(),
		                                tanf(15.f * static_cast<float>(M_PI) / 180.f),
		                                settings.IsWide() ? 16.f / 9.f : 4.f / 3.f);
		view->Prepare(cam, FogDistance, time);
		gfx.Scene(view->GetScene(), nullptr, 0);
		// out of the dark
		const float dark = std::max(1.f - time * 0.5f, 0.f);
		gfx.SetSqueeze(1.f, 0.f);
		gfx.Rect(0, 0, ViewW + 1, ViewH + 1,
		         RGBA(0, 0, 0, static_cast<uint32_t>(dark * 128.f)));
	}

	void DrawLogo(Gfx &gfx, const Assets &assets, float centerX, float top, float width,
	              bool wide) {
		constexpr int Lines = 64;
		// Where the letters are, with an empty pixel around them. The rest stays out, as
		// it is not the same on all sides, and what is filtered at the edge of a
		// picture is mixed with whatever comes after it in the video memory.
		constexpr float X0 = 2.f, X1 = 202.f, Y0 = 10.f, Y1 = 41.f;
		const float half = width * 0.5f * (wide ? WideSqueeze : 1.f),
		            height = width * (Y1 - Y0) / (X1 - X0);
		static const int corners[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}};
		PictureVertex vertices[6];
		for (int i = 0; i < 6; i++) {
			const int right = corners[i][0], low = corners[i][1];
			vertices[i] = {centerX + (right ? half : -half), top + low * height,
			               right ? X1 : X0, low ? Y1 : Y0};
		}
		gfx.Picture(reinterpret_cast<const uint32_t *>(assets.GetLogo().data), Lines, vertices, 6);
	}
} // namespace ps2
