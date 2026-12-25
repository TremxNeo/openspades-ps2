// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Column voxel renderer. OpenSpades' desktop renderers need OpenGL shaders, or
// (SWMapRenderer) several CPU cores and SSE. The EE has one core and a small
// cache, so this walks one ray per screen column across the map grid and fills
// that column front to back. Face shading and fog follow SWMapRenderer and
// SWRenderer::ApplyFog.

#include "render.h"

#include <cmath>
#include <cstring>

using spades::IntVector3;
using spades::Vector3;
using spades::client::GameMap;

namespace ps2 {
	namespace {
		// 90 degrees across; FocalY accounts for 320x224 not having square pixels on a 4:3 TV.
		constexpr float FocalX = ScreenW * 0.5f;
		constexpr float FocalY = FocalX * (4.f / 3.f) * (float)ScreenH / (float)ScreenW;
		constexpr float FogDistance = 128.f;
		constexpr float NearClip = 0.01f;

		/**
		 * The EE has no count-trailing-zeros instruction and `__builtin_ctz` calls
		 * into libgcc. The exponent of the lowest set bit as a float does it inline.
		 * `v` must not be zero.
		 */
		inline int CountTrailingZeros(uint64_t v) {
			uint32_t word = static_cast<uint32_t>(v);
			int base = 0;
			if (!word) {
				word = static_cast<uint32_t>(v >> 32);
				base = 32;
			}
			union {
				float f;
				uint32_t u;
			} lowest;
			lowest.f = static_cast<float>(static_cast<int32_t>(word & (0U - word)));
			return base + static_cast<int>((lowest.u >> 23) & 0xff) - 127;
		}

		inline int PixelEdge(float y) {
			if (y <= 0.f)
				return 0;
			if (y >= (float)ScreenH)
				return ScreenH;
			return static_cast<int>(y + 0.5f);
		}

		struct Column {
			uint32_t *pixels;
			/** Everything above `lo` and from `hi` down is already drawn. */
			int lo, hi;

			/** `color` is only asked for if some pixel is still free. */
			template <class ColorFn> inline void Fill(float top, float bottom, ColorFn color) {
				int y0 = PixelEdge(top), y1 = PixelEdge(bottom);
				if (y0 < lo)
					y0 = lo;
				if (y1 > hi)
					y1 = hi;
				while (y0 < y1 && pixels[y0])
					y0++;
				if (y0 >= y1)
					return;
				const uint32_t c = color();
				for (int y = y0; y < y1; y++)
					if (!pixels[y])
						pixels[y] = c;
			}

			inline void Shrink() {
				while (lo < hi && pixels[lo])
					lo++;
				while (hi > lo && pixels[hi - 1])
					hi--;
			}
		};

		struct Fog {
			uint32_t redBlue, green;

			explicit Fog(IntVector3 c)
			    : redBlue(static_cast<uint32_t>(c.x) | (static_cast<uint32_t>(c.z) << 16)),
			      green(static_cast<uint32_t>(c.y) << 8) {}

			/** `shade` is in quarters (4 = full), `fog` runs 0..256. */
			inline uint32_t Apply(uint32_t color, int shade, uint32_t fog) const {
				uint32_t rb = color & 0x00ff00ff;
				uint32_t g = color & 0x0000ff00;
				// a block the spade has damaged is drawn darker
				if ((color >> 24) < 100)
					shade >>= 1;
				rb = ((rb * shade) >> 2) & 0x00ff00ff;
				g = ((g * shade) >> 2) & 0x0000ff00;
				uint32_t keep = 256 - fog;
				rb = ((rb * keep + redBlue * fog) >> 8) & 0x00ff00ff;
				g = ((g * keep + green * fog) >> 8) & 0x0000ff00;
				return 0x80000000U | rb | g;
			}
		};

		inline uint32_t FogFactor(float dist) {
			int f = static_cast<int>(dist * (256.f / FogDistance));
			return f > 256 ? 256 : static_cast<uint32_t>(f);
		}
	} // namespace

	Camera Camera::Look(Vector3 eye, Vector3 front) {
		Camera c;
		c.x = eye.x;
		c.y = eye.y;
		c.z = eye.z;
		float flat = sqrtf(front.x * front.x + front.y * front.y);
		if (flat < 0.0001f)
			flat = 0.0001f;
		c.cosYaw = front.x / flat;
		c.sinYaw = front.y / flat;
		c.tanPitch = front.z / flat;
		return c;
	}

	float Camera::Horizon() const { return ScreenH * 0.5f - tanPitch * FocalY; }

	Vector3 Camera::ToView(Vector3 p) const {
		float dx = p.x - x, dy = p.y - y;
		return spades::MakeVector3(-dx * sinYaw + dy * cosYaw, p.z - z,
		                           dx * cosYaw + dy * sinYaw);
	}

	void Camera::ViewToScreen(Vector3 v, float &sx, float &sy) const {
		float inv = 1.f / v.z;
		sx = ScreenW * 0.5f + v.x * FocalX * inv;
		sy = Horizon() + v.y * FocalY * inv;
	}

	void RenderWorld(const GameMap &map, const Camera &cam, int topZ, IntVector3 fogColor,
	                 uint32_t *fb) {
		const Fog fog(fogColor);
		const uint32_t sky = fog.Apply(100U << 24, 4, 256);
		const float horizon = cam.Horizon();
		const int startX = static_cast<int>(floorf(cam.x));
		const int startY = static_cast<int>(floorf(cam.y));

		std::memset(fb, 0, FrameSize * sizeof(uint32_t));

		// screen offset (per unit of scale) of the highest thing anywhere on the map
		const float reach = topZ < cam.z ? topZ - cam.z : 0.f;

		for (int sx = 0; sx < ScreenW; sx++) {
			// ray for this column; `t` below is distance along the view direction
			const float u = (sx + 0.5f - ScreenW * 0.5f) / FocalX;
			float dirX = cam.cosYaw - u * cam.sinYaw;
			float dirY = cam.sinYaw + u * cam.cosYaw;
			if (fabsf(dirX) < 1.e-5f)
				dirX = 1.e-5f;
			if (fabsf(dirY) < 1.e-5f)
				dirY = 1.e-5f;
			const float lengthScale = sqrtf(1.f + u * u);
			const float maxT = FogDistance / lengthScale;

			int mx = startX, my = startY;
			const int stepX = dirX > 0.f ? 1 : -1;
			const int stepY = dirY > 0.f ? 1 : -1;
			const float deltaX = fabsf(1.f / dirX);
			const float deltaY = fabsf(1.f / dirY);
			float nextX = (dirX > 0.f ? (mx + 1 - cam.x) : (cam.x - mx)) * deltaX;
			float nextY = (dirY > 0.f ? (my + 1 - cam.y) : (cam.y - my)) * deltaY;

			Column column{fb + sx * ScreenH, 0, ScreenH};
			float t0 = 0.f;
			float scale0 = FocalY / NearClip; // pixels per block where the ray enters
			int sideShade = 4;
			uint64_t previous = 0;

			while (t0 < maxT && column.lo < column.hi) {
				const float t1 = nextX < nextY ? nextX : nextY;
				const float scale1 = FocalY / (t1 > NearClip ? t1 : NearClip);
				const bool inside = static_cast<unsigned>(mx) < 512U &&
				                    static_cast<unsigned>(my) < 512U;
				// beyond the edge of the map there is only the water layer
				const uint64_t solid = inside ? map.GetSolidMapWrapped(mx, my) : (1ULL << 63);

				if (solid) {
					const float top = static_cast<float>(CountTrailingZeros(solid)) - cam.z;
					// skip the column if all of it is behind what is already drawn
					if (horizon + top * (top < 0.f ? scale0 : scale1) < column.hi - 0.5f) {
						auto colorAt = [&](int z) -> uint32_t {
							return inside ? map.GetColor(mx, my, z) : map.GetColorWrapped(mx, my, z);
						};

						// side faces first (nearest), only where the neighbour is open
						uint64_t open = t0 > NearClip ? solid & ~previous : 0;
						while (open) {
							const int z = CountTrailingZeros(open);
							open &= open - 1;
							const float y = horizon + (z - cam.z) * scale0;
							if (y >= column.hi)
								break;
							if (y + scale0 > column.lo)
								column.Fill(y, y + scale0, [&] {
									return fog.Apply(colorAt(z), sideShade,
									                 FogFactor(t0 * lengthScale));
								});
						}

						// top faces below the eye, highest first
						uint64_t tops = solid & ~(solid << 1);
						while (tops) {
							const int z = CountTrailingZeros(tops);
							tops &= tops - 1;
							if (z > cam.z)
								column.Fill(horizon + (z - cam.z) * scale1,
								            horizon + (z - cam.z) * scale0, [&] {
									            return fog.Apply(
									              colorAt(z), 4,
									              FogFactor((t0 + t1) * 0.5f * lengthScale));
								            });
						}

						// ceilings above the eye, lowest first
						uint64_t bottoms = solid & ~(solid >> 1) & ~(1ULL << 63);
						if (bottoms) {
							int found[32], count = 0;
							for (; bottoms; bottoms &= bottoms - 1)
								found[count++] = CountTrailingZeros(bottoms);
							while (count--) {
								const int z = found[count];
								if (z + 1 < cam.z)
									column.Fill(horizon + (z + 1 - cam.z) * scale0,
									            horizon + (z + 1 - cam.z) * scale1, [&] {
										            return fog.Apply(
										              colorAt(z), 2,
										              FogFactor((t0 + t1) * 0.5f * lengthScale));
									            });
							}
						}

						column.Shrink();
					}
				}

				previous = solid;
				scale0 = scale1;
				if (nextX < nextY) {
					mx += stepX;
					t0 = nextX;
					nextX += deltaX;
					sideShade = 3;
				} else {
					my += stepY;
					t0 = nextY;
					nextY += deltaY;
					sideShade = stepY > 0 ? 4 : 3;
				}

				// stop once nothing further along could show above what is drawn
				if (column.hi <= horizon + reach * scale0)
					break;
			}

			for (int y = column.lo; y < column.hi; y++)
				if (!column.pixels[y])
					column.pixels[y] = sky;
			for (int y = 0; y < column.lo; y++)
				if (!column.pixels[y])
					column.pixels[y] = sky;
			for (int y = column.hi; y < ScreenH; y++)
				if (!column.pixels[y])
					column.pixels[y] = sky;
		}
	}
} // namespace ps2
