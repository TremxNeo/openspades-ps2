// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "map_screen.h"

#include <cstdio>
#include <malloc.h>
#include <new>

#include "hud.h"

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
	} // namespace

	void MapScreen::Draw(Gfx &gfx, const SurfaceMap &surface,
	                     spades::client::World &world, spades::client::Player &player,
	                     const Settings &settings) {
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
		DrawMapPlayers(gfx, world, player, 0.f, 0.f, Left, Top, Width / MapSize, Height / MapSize,
		               Width, Height);

		static const char *const smallMap[] = {"near", "far", "off"};
		const float x = Left + Width + 18.f;
		const spades::Vector3 p = player.GetPosition();
		char text[32];
		std::snprintf(text, sizeof(text), "You are in %c%d", 'A' + (static_cast<int>(p.x) & 511) / 64,
		              (static_cast<int>(p.y) & 511) / 64 + 1);
		DrawText(gfx, x, Top, text, white);
		std::snprintf(text, sizeof(text), "Small map: %s",
		              smallMap[static_cast<int>(settings.smallMap)]);
		DrawText(gfx, x, Top + 40.f, text, white);
		DrawText(gfx, x, Top + 58.f, "D-pad left / right", grey);
		DrawText(gfx, x, Top + Height - 36.f, "D-pad up", grey);
		DrawText(gfx, x, Top + Height - 18.f, "closes the map", grey);
	}
} // namespace ps2
