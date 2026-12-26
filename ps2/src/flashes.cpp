// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "flashes.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include <Client/GameMap.h>

#include "bits.h"
#include "clip.h"
#include "surface_map.h"

using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;

namespace ps2 {
	namespace {
		/** As in `Client::GrenadeExplosion`, where 1 is as bright as red gets. */
		constexpr float FlashColor[3] = {1.f, .55f, .2f};

		/** What is left of the light at some part of the radius, and nothing at the end of it. */
		float Reach(float powered, float radius) {
			const float left = 1.f - powered / (radius * radius);
			return left > 0.f ? left * left : 0.f;
		}
	} // namespace

	void Flashes::Add(Vector3 origin, float radius, float strength, float time) {
		if (flashes.size() >= MaxFlashes) {
			// the one that is nearly gone makes room
			auto weakest = std::min_element(
			  flashes.begin(), flashes.end(), [](const Flash &a, const Flash &b) {
				  return a.timeLeft * a.radius < b.timeLeft * b.radius;
			  });
			if (weakest->timeLeft * weakest->radius > time * radius)
				return;
			*weakest = std::move(flashes.back());
			flashes.pop_back();
		}
		flashes.push_back({origin, radius, strength, time, time, false, {}});
	}

	void Flashes::Update(float dt) {
		for (std::size_t i = 0; i < flashes.size();) {
			flashes[i].timeLeft -= dt;
			if (flashes[i].timeLeft > 0.f) {
				i++;
				continue;
			}
			if (i + 1 < flashes.size())
				flashes[i] = std::move(flashes.back());
			flashes.pop_back();
		}
	}

	Vector3 Flashes::LightAt(Vector3 position) const {
		float sum = 0.f;
		for (const Flash &f : flashes)
			sum += Reach((position - f.origin).GetPoweredLength(), f.radius) * f.strength *
			       f.timeLeft / f.time;
		return MakeVector3(FlashColor[0], FlashColor[1], FlashColor[2]) * sum;
	}

	void Flashes::FindFaces(Flash &flash, const GameMap &map, const SurfaceMap &surface) {
		flash.found = true;
		const Vector3 at = flash.origin;
		const int radius = static_cast<int>(flash.radius);
		const int cx = static_cast<int>(floorf(at.x)), cy = static_cast<int>(floorf(at.y)),
		          cz = static_cast<int>(floorf(at.z));
		const int top = std::max(cz - radius, 0), bottom = std::min(cz + radius, 63);
		if (top > bottom)
			return;
		const uint64_t near = (~0ULL >> (63 - bottom)) & (~0ULL << top);
		const auto add = [&](int x, int y, int z, BlockSide side) {
			if (flash.faces.size() >= MaxFaces)
				return;
			const FaceCorners c(side, static_cast<float>(x), static_cast<float>(y), 0.f);
			const int across = side <= BlockSide::East ? 0 : side <= BlockSide::South ? 1 : 2;
			const float origin[3] = {at.x, at.y, at.z - static_cast<float>(z)};
			const float ahead = fabsf(origin[across] - c.first[across]);
			const int u = across == 0 ? 1 : 0, v = across == 2 ? 1 : 2;
			Face face = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int8_t>(z), side,
			             true, {}};
			int most = 0;
			for (int i = 0; i < 4; i++) {
				const float du = (i & 1 ? c.last : c.first)[u] - origin[u],
				            dv = (i & 2 ? c.last : c.first)[v] - origin[v];
				const float powered = du * du + dv * dv + ahead * ahead;
				// some of it comes from all around, as the fire is not just a point
				const float facing = std::min(ahead / sqrtf(powered + .01f) * 1.2f + .15f, 1.f);
				face.bright[i] =
				  static_cast<uint8_t>(Reach(powered, flash.radius) * facing * 255.f);
				most = std::max<int>(most, face.bright[i]);
			}
			if (most < 2)
				return;
			// not through walls, and the middle of the face is not in the block itself
			Vector3 middle = MakeVector3((c.first[0] + c.last[0]) * .5f, (c.first[1] + c.last[1]) * .5f,
			                             (c.first[2] + c.last[2]) * .5f + static_cast<float>(z));
			middle += (at - middle) * (.1f / std::max(ahead, .2f));
			if (surface.IsVisible(at, middle))
				flash.faces.push_back(face);
		};
		// the closest columns first, in case there are too many
		const auto isFar = [&](int dx, int dy) {
			// from the closest corner
			const int x = std::max(std::abs(dx) - 1, 0), y = std::max(std::abs(dy) - 1, 0);
			return x * x + y * y > radius * radius;
		};
		for (int ring = 0; ring <= radius + 1; ring++)
			for (int dy = -ring; dy <= ring; dy++)
				for (int dx = -ring; dx <= ring; dx += (dy == -ring || dy == ring || !ring) ? 1 : ring * 2) {
					if (isFar(dx, dy))
						continue;
					const int x = cx + dx, y = cy + dy;
					if (x < 0 || y < 0 || x >= 512 || y >= 512)
						continue;
					const uint64_t solid = map.GetSolidMapWrapped(x, y), wanted = solid & near;
					// tops below the light, and ceilings above it
					uint64_t faces = wanted & ~(solid << 1) & (~0ULL << std::min(cz + 1, 63));
					for (; faces; faces &= faces - 1)
						add(x, y, CountTrailingZeros(faces), BlockSide::Top);
					faces = cz > 0 ? wanted & ~(solid >> 1) & ~(1ULL << 63) & ((1ULL << std::min(cz, 63)) - 1) : 0;
					for (; faces; faces &= faces - 1)
						add(x, y, CountTrailingZeros(faces), BlockSide::Bottom);
					// the sides that look towards it
					if (dx) {
						faces = wanted & ~map.GetSolidMapWrapped(dx > 0 ? x - 1 : x + 1, y);
						for (; faces; faces &= faces - 1)
							add(x, y, CountTrailingZeros(faces), dx > 0 ? BlockSide::West : BlockSide::East);
					}
					if (dy) {
						faces = wanted & ~map.GetSolidMapWrapped(x, dy > 0 ? y - 1 : y + 1);
						for (; faces; faces &= faces - 1)
							add(x, y, CountTrailingZeros(faces), dy > 0 ? BlockSide::North : BlockSide::South);
					}
				}
	}

	void Flashes::AddTriangles(std::vector<SolidVertex> &triangles, const GameMap &map,
	                           const SurfaceMap &surface, const Camera &cam,
	                           const Atmosphere &atmosphere, bool canHideLight) {
		const Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);
		const ViewClipper clipper(cam, 0.1f);
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;
		std::size_t faces = 0;
		for (Flash &flash : flashes) {
			const Vector3 v = cam.ToView(flash.origin);
			// how far it is from the sides of the picture
			const float beside = std::max(fabsf(v.x) - v.z * cam.tanX, fabsf(v.y) - v.z * cam.tanY);
			if (v.z < -flash.radius || beside > flash.radius * 1.5f)
				continue;
			const bool isNew = !flash.found;
			if (isNew)
				FindFaces(flash, map, surface);
			if (isNew && !canHideLight) {
				// what is behind something would shine through it
				bool visible = false;
				for (std::size_t i = 0; i < flash.faces.size(); i++) {
					Face &f = flash.faces[i];
					if (!(i & 1)) {
						const FaceCorners c(f.side, f.x, f.y, 0.f);
						Vector3 middle = MakeVector3((c.first[0] + c.last[0]) * .5f,
						                             (c.first[1] + c.last[1]) * .5f,
						                             (c.first[2] + c.last[2]) * .5f + f.z);
						const Vector3 way = eye - middle;
						middle += way * (.3f / std::max(way.GetLength(), .3f));
						visible = surface.IsVisible(eye, middle);
					}
					f.visible = visible;
				}
			}
			const Vector3 way = eye - flash.origin;
			const float left = flash.timeLeft / flash.time;
			const float strength = flash.strength * left * left * (128.f / 255.f) *
			                       atmosphere.GetSeenLight(sqrtf(way.x * way.x + way.y * way.y));
			for (const Face &f : flash.faces) {
				if (!f.visible || faces >= MaxFaces)
					continue;
				const FaceCorners c(f.side, f.x, f.y, 0.f);
				const int across = f.side <= BlockSide::East ? 0 : f.side <= BlockSide::South ? 1 : 2;
				const float place[3] = {eye.x, eye.y, eye.z - f.z};
				const bool far = f.side == BlockSide::East || f.side == BlockSide::South ||
				                 f.side == BlockSide::Bottom;
				if ((place[across] > c.first[across]) != far)
					continue; // from behind
				const int u = across == 0 ? 1 : 0, w = across == 2 ? 1 : 2;
				Corner corners[4];
				for (int i = 0; i < 4; i++) {
					float p[3] = {c.first[0], c.first[1], c.first[2]};
					if (i & 1)
						p[u] = c.last[u];
					if (i & 2)
						p[w] = c.last[w];
					const Vector3 at = cam.ToView(MakeVector3(p[0], p[1], p[2] + f.z));
					corners[i] = {at.x, at.y, at.z, f.bright[i] * strength, 0.f};
				}
				const ViewClipper::Side where = clipper.Check(corners, 4);
				if (where == ViewClipper::Side::Outside)
					continue;
				faces++;
				const auto project = [&](const Corner &p) {
					const float q = 1.f / p.ahead;
					uint32_t color = 0x80000000U;
					for (int k = 0; k < 3; k++)
						color |= static_cast<uint32_t>(std::min(p.u * FlashColor[k], 255.f)) << (k * 8);
					// a hair closer than the block
					return SolidVertex{ViewW * .5f + p.right * q * scaleX, ViewH * .5f + p.down * q * scaleY,
					                   std::min(WorldDepth * 1.006f / std::max(p.ahead - .02f, .05f), 1.f),
					                   color};
				};
				if (where == ViewClipper::Side::Inside) {
					SolidVertex shown[4];
					for (int i = 0; i < 4; i++)
						shown[i] = project(corners[i]);
					for (int i : {0, 1, 2, 1, 2, 3})
						triangles.push_back(shown[i]);
					continue;
				}
				Corner polygon[MaxClipped] = {corners[0], corners[1], corners[3], corners[2]};
				const int n = clipper.Clip(polygon, 4);
				for (int i = 2; i < n; i++)
					for (int k : {0, i - 1, i})
						triangles.push_back(project(polygon[k]));
			}
		}
	}
} // namespace ps2
