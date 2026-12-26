// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "surface_map.h"

#include <algorithm>
#include <cstring>

#include "atmosphere.h"
#include "flashes.h"
#include "flashlights.h"

using spades::client::GameMap;

namespace ps2 {
	namespace {
		/** How far away the walls are that corner shading looks at. */
		constexpr int WallDistances[3] = {1, 2, 4};
	} // namespace

	SurfaceMap::SurfaceMap(GameMap &map, spades::IntVector3 fogColor)
	    : map(map), highestZ(63) {
		std::memset(sunEnd, 64, sizeof(sunEnd));

		const Lighting lighting(fogColor);
		shade = lighting.Get(0.f, Lighting::SkyOnTop);
		for (int sun = 0; sun < 2; sun++)
			for (int sky = 0; sky <= SkySteps; sky++) {
				const spades::Vector3 v = lighting.Get(
				  sun * Lighting::SunOnTop, Lighting::SkyOnTop * sky / static_cast<float>(SkySteps));
				const float parts[3] = {v.x, v.y, v.z};
				for (int i = 0; i < 3; i++)
					light[sun][sky][i] =
					  static_cast<uint8_t>(std::min(parts[i] * 256.f + 0.5f, 255.f));
			}
		for (int i = 0; i < 3; i++)
			for (int h = 0; h < 16; h++) {
				const int d = WallDistances[i];
				hidden[i][h] = static_cast<uint8_t>(32 * h * h / (h * h + d * d));
			}

		for (int x = 0; x < map.Width(); x++)
			for (int y = 0; y < map.Height(); y++)
				ReadColumn(x, y);

		map.AddListener(this);
	}

	SurfaceMap::~SurfaceMap() { map.RemoveListener(this); }

	spades::Vector3 SurfaceMap::LightAt(spades::Vector3 position) const {
		if (IsNight())
			return spades::MakeVector3(1.f, 1.f, 1.f);
		const spades::IntVector3 p = position.Floor();
		const spades::Vector3 light =
		  IsSunny(p.x, p.y, p.z) ? spades::MakeVector3(1.f, 1.f, 1.f) : shade;
		return flashes ? light + flashes->LightAt(position) : light;
	}

	spades::Vector3 SurfaceMap::LampsAt(spades::Vector3 position, bool own) const {
		spades::Vector3 light = spades::MakeVector3(0.f, 0.f, 0.f);
		if (flashes)
			light += flashes->LightAt(position);
		if (flashlights)
			light += flashlights->LightAt(map, position);
		if (flashlights && own)
			light += flashlights->OwnLightAt(position);
		const auto shown = [](float v) { return sqrtf(std::max(0.f, std::min(v, 1.f))); };
		return spades::MakeVector3(shown(light.x), shown(light.y), shown(light.z));
	}

	spades::Vector3 SurfaceMap::CloseLight() const {
		return flashlights ? flashlights->CloseLight() : spades::MakeVector3(0.f, 0.f, 0.f);
	}

	bool SurfaceMap::IsVisible(spades::Vector3 eye, spades::Vector3 point) const {
		// one column of blocks at a time
		const spades::Vector3 d = point - eye;
		int x = static_cast<int>(floorf(eye.x)), y = static_cast<int>(floorf(eye.y));
		const int endX = static_cast<int>(floorf(point.x)), endY = static_cast<int>(floorf(point.y));
		const int stepX = d.x < 0.f ? -1 : 1, stepY = d.y < 0.f ? -1 : 1;
		const float perX = d.x != 0.f ? 1.f / fabsf(d.x) : 1e6f;
		const float perY = d.y != 0.f ? 1.f / fabsf(d.y) : 1e6f;
		float nextX = (d.x < 0.f ? eye.x - x : x + 1 - eye.x) * perX;
		float nextY = (d.y < 0.f ? eye.y - y : y + 1 - eye.y) * perY;
		float t = 0.f;
		int left = abs(endX - x) + abs(endY - y);
		if (left > 256)
			return false;
		for (;; left--) {
			const float leave = left > 0 ? std::min(nextX, nextY) : 1.f;
			if (x >= 0 && y >= 0 && x < 512 && y < 512) {
				const uint32_t cell = At(x, y);
				const float z0 = eye.z + d.z * t, z1 = eye.z + d.z * std::min(leave, 1.f);
				const int low = static_cast<int>(floorf(std::max(z0, z1)));
				if (low >= Top(cell)) {
					if (!(cell & Complex))
						return false;
					const int high = std::max(static_cast<int>(floorf(std::min(z0, z1))), 0);
					for (int z = high; z <= std::min(low, 63); z++)
						if (map.IsSolid(x, y, z))
							return false;
				}
			}
			if (left <= 0)
				return true;
			t = leave;
			if (nextX < nextY) {
				nextX += perX;
				x += stepX;
			} else {
				nextY += perY;
				y += stepY;
			}
		}
	}

	void SurfaceMap::ReadColumn(int x, int y) {
		const uint64_t solid = map.GetSolidMapWrapped(x, y);
		int top = 0;
		while (top < 63 && !((solid >> top) & 1))
			top++;
		uint32_t cell = static_cast<uint32_t>(top) << 26;
		if (solid != (~0ULL << top))
			cell |= Complex;
		cell |= ShownColor(map.GetColor(x, y, top));
		cells[IndexX(x) + IndexY(y)] = cell;
		int low = top;
		if (cell & Complex)
			for (low = 63; low > top && ((solid >> (low - 1)) & 1); low--) {
			}
		ground[GroundX(x) + GroundY(y)] = static_cast<uint8_t>(low);
		if (top < highestZ)
			highestZ = top;
	}

	void SurfaceMap::SetLight(Light l) {
		if (kind == l)
			return;
		kind = l;
		std::function<void(int, int)> muted;
		listener.swap(muted);
		std::memset(sunEnd, 64, sizeof(sunEnd));
		changed.clear();
		isChanged.reset();

		if (kind == Light::Sun) {
			// A ray can only end where the block before it on its way is not solid.
			for (int x = 0; x < 512; x++) {
				uint8_t *const rays = sunEnd + (x << 9);
				uint64_t before = map.GetSolidMapWrapped(x, 511);
				for (int y = 0; y < 512; y++) {
					const uint64_t solid = map.GetSolidMapWrapped(x, y);
					uint64_t ends = solid & ~(before << 1);
					for (int z = 0; ends; z++, ends >>= 1) {
						if (!(ends & 1))
							continue;
						uint8_t &ray = rays[(y - z) & 511];
						if (z < ray)
							ray = static_cast<uint8_t>(z);
					}
					before = solid;
				}
			}
		}
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++)
				if (kind != Light::Plain)
					Shade(x, y);
				else
					ReadColumn(x, y);
		listener.swap(muted);
	}

	void SurfaceMap::Shade(int x, int y) {
		const uint32_t ix[7] = {IndexX(x - 4), IndexX(x - 2), IndexX(x - 1), IndexX(x),
		                        IndexX(x + 1), IndexX(x + 2), IndexX(x + 4)};
		const uint32_t iy[7] = {IndexY(y - 4), IndexY(y - 2), IndexY(y - 1), IndexY(y),
		                        IndexY(y + 1), IndexY(y + 2), IndexY(y + 4)};
		uint32_t &cell = cells[ix[3] + iy[3]];
		const int top = Top(cell);

		int sky = SkySteps;
		if (top < 63) { // water has no corners
			// in each of the 8 directions, the wall that hides most of the sky
			int sum = 0;
			for (int dx = -1; dx <= 1; dx++)
				for (int dy = -1; dy <= 1; dy++) {
					if (!dx && !dy)
						continue;
					int most = 0;
					for (int i = 0; i < 3; i++) {
						const int wall =
						  Top(cells[ix[3 + dx * (i + 1)] + iy[3 + dy * (i + 1)]]);
						if (wall < top)
							most = std::max<int>(most, hidden[i][std::min(top - wall, 15)]);
					}
					sum += most;
				}
			sky = (256 - sum) * SkySteps / 256;
		}
		const bool sunny = IsSunny(x, y, top);
		const uint8_t(&l)[3] = light[sunny][sky];
		const uint32_t color = ShownColor(map.GetColor(x, y, top));
		const uint32_t before = cell;
		cell = (cell & ~(ColorMask | Shaded)) | (sunny ? 0U : +Shaded) |
		       (((color & 0xffU) * l[0]) >> 8) | ((((color >> 8) & 0xffU) * l[1]) & 0xff00U) |
		       ((((color >> 16) * l[2]) & 0xff00U) << 8);
		if (cell != before && listener)
			listener(x, y);
	}

	void SurfaceMap::TraceSun(int x, int start, int z) {
		uint8_t &ray = sunEnd[(x << 9) + start];
		const int before = ray;
		if ((map.GetSolidMapWrapped(x, start + z) >> z) & 1) {
			ray = static_cast<uint8_t>(std::min(before, z));
		} else if (before == z) {
			// the ray goes on to the next block on its way
			while (++z < 64 && !((map.GetSolidMapWrapped(x, start + z) >> z) & 1)) {
			}
			ray = static_cast<uint8_t>(z);
		}
		if (ray == before)
			return;
		// tops between the old and the new end
		for (int i = std::min<int>(before, ray); i <= std::max<int>(before, ray) && i < 64; i++) {
			const int y = (start + i) & 511;
			if (Top(At(x, y)) == i)
				Shade(x, y);
			else if (listener)
				listener(x, y);
		}
	}

	void SurfaceMap::GameMapChanged(int x, int y, int z, GameMap *) {
		const int before = Top(At(x, y));
		ReadColumn(x, y);
		if (listener) {
			// the sides of its neighbours can be open or closed now
			listener(x, y);
			listener((x + 1) & 511, y);
			listener((x - 1) & 511, y);
			listener(x, (y + 1) & 511);
			listener(x, (y - 1) & 511);
		}
		if (kind == Light::Plain)
			return;
		if (kind == Light::Sun)
			TraceSun(x, (y - z) & 511, z);
		Shade(x, y);
		const uint32_t column = (static_cast<uint32_t>(x) << 9) + y;
		if (Top(At(x, y)) != before && !isChanged[column]) {
			isChanged[column] = true;
			changed.push_back(column);
		}
	}

	void SurfaceMap::Update() {
		for (int i = 0; i < 16 && !changed.empty(); i++) {
			const uint32_t column = changed.back();
			changed.pop_back();
			isChanged[column] = false;
			const int x = column >> 9, y = column & 511;
			// just the places that look at this one
			for (int distance : WallDistances)
				for (int dx = -1; dx <= 1; dx++)
					for (int dy = -1; dy <= 1; dy++)
						if (dx || dy)
							Shade((x + dx * distance) & 511, (y + dy * distance) & 511);
		}
	}
} // namespace ps2
