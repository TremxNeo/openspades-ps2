// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "map_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <malloc.h>
#include <new>
#include <vector>

#include "language.h"
#include "ui.h"

namespace ps2 {
	namespace {
		constexpr int MapSize = 512, SquareSize = 64;
		constexpr float Top = 42.f, Height = 384.f;
		// pixels are a little narrower than high on a 4:3 screen
		constexpr float Left = 52.f, Width = 400.f;

		/** The left half of the map, and below it the right half. */
		void Fill(uint32_t *out, const SurfaceMap &surface) {
			const uint32_t *const cells = surface.Cells();
			for (int half = 0; half < MapSize; half += PictureWidth)
				for (int y = 0; y < MapSize; y++) {
					const uint32_t *const row = cells + SurfaceMap::IndexY(y);
					for (int x = half; x < half + PictureWidth; x++)
						*out++ = (row[SurfaceMap::IndexX(x)] & SurfaceMap::ColorMask) | 0x80000000U;
				}
		}

		/**
		 * The names of those who are marked (`cg_minimapPlayerNames`). The nearest come first;
		 * where there is no room left for a name, it would only make others unreadable.
		 */
		void DrawNames(Gfx &gfx, spades::client::World &world, const MapViewpoint &viewpoint) {
			struct Name {
				float distance, x, y;
				spades::client::Player *player;
			};
			std::vector<Name> names;
			for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
				auto p = world.GetPlayer(static_cast<unsigned int>(i));
				if (!p || !p->IsAlive() || p->IsSpectator() || p->GetId() == viewpoint.player ||
				    (viewpoint.team < 2 && p->GetTeamId() != viewpoint.team))
					continue;
				const spades::Vector3 at = p->GetPosition();
				if (at.x < 0.f || at.y < 0.f || at.x > MapSize || at.y > MapSize)
					continue;
				const float dx = at.x - viewpoint.position.x, dy = at.y - viewpoint.position.y;
				names.push_back({dx * dx + dy * dy, Left + at.x * (Width / MapSize),
				                 Top + at.y * (Height / MapSize), &*p});
			}
			std::sort(names.begin(), names.end(),
			          [](const Name &a, const Name &b) { return a.distance < b.distance; });

			struct Box {
				float x, y, w;
			};
			// the letters are this high, and begin this far below the top of their pictures
			constexpr float High = 13.f, Above = 3.f, Icon = 7.f;
			std::vector<Box> taken;
			for (const Name &name : names) {
				const std::string text = FitText(PlainText(name.player->GetName()), 110.f);
				const float w = TextWidth(text.c_str());
				const Box places[] = {{name.x - w * .5f, name.y - Icon - High, w},
				                      {name.x - w * .5f, name.y + Icon, w},
				                      {name.x + Icon + 2.f, name.y - High * .5f, w},
				                      {name.x - Icon - 2.f - w, name.y - High * .5f, w}};
				for (const Box &place : places) {
					if (place.x < Left || place.x + w > Left + Width || place.y < Top ||
					    place.y + High > Top + Height ||
					    std::any_of(taken.begin(), taken.end(), [&](const Box &other) {
						    return place.x < other.x + other.w + 4.f && other.x < place.x + w + 4.f &&
						           fabsf(place.y - other.y) < High;
					    }))
						continue;
					taken.push_back(place);
					DrawText(gfx, place.x + 1.f, place.y - Above + 1.f, text.c_str(), RGBA(0, 0, 0, 96));
					DrawText(gfx, place.x, place.y - Above, text.c_str(), RGBA(128, 128, 128, 112));
					break;
				}
			}
		}
	} // namespace

	void MapScreen::Draw(Gfx &gfx, const SurfaceMap &surface, spades::client::World &world,
	                     const MapViewpoint &viewpoint, const Settings &settings) {
		if (!picture)
			picture.reset(static_cast<uint32_t *>(memalign(128, MapSize * MapSize * 4)));
		if (!picture)
			throw std::bad_alloc();
		if (!filled)
			Fill(picture.get(), surface);
		filled = true;
		const uint32_t *const pixels = picture.get();

		const uint32_t white = RGBA(128, 128, 128), grey = RGBA(80, 80, 80);
		gfx.Rect(0, 0, ViewW + 1, ViewH + 1, RGBA(12, 14, 18));
		const float squeeze = settings.IsWide() ? WideSqueeze : 1.f, center = ViewW * 0.5f;
		gfx.SetSqueeze(squeeze, center);

		// in strips, because a triangle may not use too many lines
		constexpr int Strips = MapSize / SquareSize, Count = 2 * Strips * 6;
		PictureVertex vertices[Count];
		for (int i = 0; i < Count; i++) {
			static const int corners[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}};
			const int strip = i / 6, half = strip / Strips, right = corners[i % 6][0];
			const int row = strip % Strips + corners[i % 6][1];
			const float x = Left + (half + right) * Width * 0.5f;
			vertices[i] = {center + (x - center) * squeeze, Top + row * Height / Strips,
			               static_cast<float>(right * PictureWidth),
			               static_cast<float>(half * MapSize + row * SquareSize)};
		}
		gfx.Picture(pixels, MapSize * 2, vertices, Count);

		// the grid that map squares are named after
		for (int i = 0; i <= MapSize / SquareSize; i++) {
			const float x = Left + i * Width / 8.f, y = Top + i * Height / 8.f;
			gfx.Rect(x, Top, 1.f, Height + 1.f, RGBA(0, 0, 0, 56));
			gfx.Rect(Left, y, Width + 1.f, 1.f, RGBA(0, 0, 0, 56));
			if (i == MapSize / SquareSize)
				break;
			const char letter[2] = {static_cast<char>('A' + i), 0},
			           digit[2] = {static_cast<char>('1' + i), 0};
			DrawText(gfx, x + (Width / 8.f - TextWidth(letter)) * 0.5f, Top - 20.f, letter, white);
			DrawText(gfx, Left - 16.f, y + Height / 16.f - 8.f, digit, white);
		}
		DrawMapIcons(gfx, world, viewpoint, 0.f, 0.f, Left, Top, Width / MapSize, Height / MapSize,
		             Width, Height);
		DrawNames(gfx, world, viewpoint);
		viewpoint.tracers->Draw(gfx, 0.f, 0.f, Left, Top, Width / MapSize, Height / MapSize, Width,
		                        Height);

		static const char *const smallMap[] = {"near", "far", "off"};
		const float x = Left + Width + 18.f;
		const spades::Vector3 p = viewpoint.position;
		const char place[3] = {static_cast<char>('A' + (static_cast<int>(p.x) & 511) / 64),
		                       static_cast<char>('1' + (static_cast<int>(p.y) & 511) / 64), 0};
		DrawText(gfx, x, Top, Say("You are in {0}", place).c_str(), white);
		DrawText(gfx, x, Top + 40.f,
		         Say("Small map: {0}", Tr(smallMap[static_cast<int>(settings.smallMap)])).c_str(),
		         white);
		DrawText(gfx, x, Top + 58.f, Tr("D-pad left / right"), grey);
		DrawText(gfx, x, Top + Height - 36.f, Tr("D-pad up"), grey);
		DrawText(gfx, x, Top + Height - 18.f, Tr("closes the map"), grey);
	}
} // namespace ps2
