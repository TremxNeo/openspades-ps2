// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// ZeroSpades has a real spotlight for the nearest flashlights, and a glow where the
// middle of the others falls on the map. Here, each of them shines a few rays on the map.
// What is between the places that they hit becomes brighter.

#include "flashlights.h"

#include <algorithm>
#include <cmath>

#include <Client/GameMap.h>
#include <Client/Player.h>

#include "assets.h"
#include "clip.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Player;
using spades::client::World;

namespace ps2 {
	std::vector<Flashlights::Place> Flashlights::places;

	namespace {
		constexpr float Pi = 3.14159265f;
		/** How far the rings are from the middle, where 1 is the edge, and how bright. */
		constexpr float RingRadius[] = {.22f, .4f, .8f}, RingBrightness[] = {.97f, .25f, 0.f};
		/** How bright the middle is, compared with what it shines on. */
		constexpr float Strength = 1.5f;
		/** Lights that get their rays anew in each frame, one after the other. */
		constexpr int MeasuredPerFrame = 2;
		/**
		 * The map is not as flat as the triangles. So these are a little closer to the eye than
		 * they should be: by this part of the distance, and at most so many blocks.
		 */
		constexpr float LiftPart = 0.25f, MostLift = 3.f;
		/** The lamp is on the forehead. */
		constexpr float LampAhead = 0.45f, LampUp = 0.15f;

		float Clamp(float v) { return std::max(0.f, std::min(v, 1.f)); }

		float ConeAngle(const Flashlights::Beam &beam) { return beam.cone * (Pi / 256.f); }

		/** Seconds until a flickering light changes: often short, and sometimes long. */
		float FlickerTime(const Flashlights::Beam &beam, bool dark) {
			const float darkness = beam.flicker / 512.f;
			const float mean = dark ? 0.07f : 0.07f * (1.f - darkness) / darkness;
			return std::max(-mean * logf(1.f - spades::SampleRandomFloat() * 0.999f), 0.02f);
		}
	} // namespace

	GameMap::RayCastResult FindWall(const GameMap &map, Vector3 from, Vector3 way) {
		GameMap::RayCastResult result = {};
		IntVector3 at = from.Floor();
		if (map.IsSolidWrapped(at.x, at.y, at.z)) {
			result.hit = result.startSolid = true;
			result.hitPos = from;
			result.hitBlock = at;
			return result;
		}
		// When the ray gets to the next block along each axis, where 1 is its end.
		constexpr float Never = 1e6f;
		const int stepX = way.x < 0.f ? -1 : 1, stepY = way.y < 0.f ? -1 : 1;
		const int stepZ = way.z < 0.f ? -1 : 1;
		const float perX = fabsf(way.x) > 1e-5f ? 1.f / fabsf(way.x) : Never;
		const float perY = fabsf(way.y) > 1e-5f ? 1.f / fabsf(way.y) : Never;
		const float perZ = fabsf(way.z) > 1e-5f ? 1.f / fabsf(way.z) : Never;
		const auto first = [](float position, int block, int step, float per) {
			if (per >= Never)
				return Never;
			return (step < 0 ? position - block : block + 1 - position) * per;
		};
		float nextX = first(from.x, at.x, stepX, perX), nextY = first(from.y, at.y, stepY, perY);
		float nextZ = first(from.z, at.z, stepZ, perZ);
		uint64_t column = map.GetSolidMapWrapped(at.x, at.y);
		for (;;) {
			float time;
			IntVector3 normal = IntVector3::Make(0, 0, 0);
			if (nextZ < nextX && nextZ < nextY) {
				time = nextZ;
				nextZ += perZ;
				at.z += stepZ;
				normal.z = -stepZ;
			} else {
				if (nextX < nextY) {
					time = nextX;
					nextX += perX;
					at.x += stepX;
					normal.x = -stepX;
				} else {
					time = nextY;
					nextY += perY;
					at.y += stepY;
					normal.y = -stepY;
				}
				column = map.GetSolidMapWrapped(at.x, at.y);
			}
			if (time >= 1.f)
				return result;
			if (at.z >= 64 || (at.z >= 0 && (column >> at.z & 1))) {
				result.hit = true;
				result.hitPos = from + way * time;
				result.hitBlock = at;
				result.normal = normal;
				return result;
			}
		}
	}

	const Flashlights::Beam &Flashlights::GetBeam(int player) const {
		static const Beam usual;
		auto it = beams.find(player);
		if (it == beams.end())
			it = beams.find(Everybody);
		return it == beams.end() ? usual : it->second;
	}

	void Flashlights::Switch(int player, bool on) {
		auto it = std::find_if(lights.begin(), lights.end(),
		                       [=](const Light &light) { return light.player == player; });
		if (!on && it != lights.end()) {
			lights.erase(it);
		} else if (on && it == lights.end()) {
			Light light = Light();
			light.player = player;
			lights.push_back(light);
		}
	}

	void Flashlights::Forget(int player) {
		Switch(player, false);
		beams.erase(player);
	}

	bool Flashlights::IsDark(int player) const {
		for (const Light &light : lights)
			if (light.player == player)
				return light.dark;
		return false;
	}

	void Flashlights::Update(float dt) {
		sinceDrawn += dt;
		for (Light &light : lights) {
			light.age += dt;
			const Beam &beam = GetBeam(light.player);
			if (!beam.flicker) {
				light.dark = false;
				light.flickerLeft = 0.f;
				continue;
			}
			light.flickerLeft -= dt;
			if (light.flickerLeft <= 0.f) {
				light.dark = !light.dark;
				light.flickerLeft = FlickerTime(beam, light.dark);
			}
		}
	}

	void Flashlights::Measure(Light &light, const Beam &beam, const GameMap &map, Vector3 lamp,
	                          Vector3 front) {
		light.measured = true;
		light.brightest = 0;
		const float edge = std::min(tanf(ConeAngle(beam) * 0.5f), 4.f);
		const Vector3 right = Vector3::Cross(front, MakeVector3(0.f, 0.f, -1.f)).Normalize();
		const Vector3 up = Vector3::Cross(right, front);
		const float reach = beam.reach;
		/** How far the last points hit something, measured along the middle of the beam. */
		float ahead[NumPoints];
		for (int i = 0; i < NumPoints; i++) {
			const int ring = (i - 1) / NumRays;
			Vector3 way = front;
			if (i) {
				const float angle = (i - 1) % NumRays * (2.f * Pi / NumRays);
				way += (right * cosf(angle) + up * sinf(angle)) * (RingRadius[ring] * edge);
			}
			const float length = way.GetLength();
			const GameMap::RayCastResult hit = FindWall(map, lamp, way * (reach / length));
			const float distance = hit.hit ? (hit.hitPos - lamp).GetLength() : reach;
			ahead[i] = distance / length;
			light.sides[i] = hit.normal;
			light.bright[i] = 0.f;
			if (!hit.hit || hit.startSolid || distance >= reach) {
				// Beyond the edge of a wall, the light goes on as if there was more of it, or the
				// triangles would bend away from the wall before they get to the edge.
				const int inside = ring > 0 ? i - NumRays : 0;
				ahead[i] = i ? ahead[inside] : reach;
				light.sides[i] = i ? light.sides[inside] : IntVector3::Make(0, 0, 0);
				light.points[i] = lamp + way * ahead[i];
				continue;
			}
			light.points[i] = hit.hitPos;
			// how directly it hits the block
			const float facing =
			  -Vector3::Dot(way, MakeVector3(hit.normal.x, hit.normal.y, hit.normal.z)) / length;
			const float left = 1.f - distance / reach;
			light.bright[i] =
			  (i ? RingBrightness[ring] : 1.f) * left * left * Clamp(facing * 1.5f + 0.1f);
			if (light.bright[i] > light.bright[light.brightest])
				light.brightest = i;
		}
	}

	void Flashlights::AddTriangles(std::vector<SolidVertex> &triangles, const Light &light,
	                               const Beam &beam, const Camera &cam,
	                               const Atmosphere &atmosphere, float strength) {
		Corner corners[NumPoints];
		strength *= 1.f - expf(light.age * -5.f);
		for (int i = 0; i < NumPoints; i++) {
			const Vector3 v = cam.ToView(light.points[i]);
			const Vector3 way = MakeVector3(cam.x, cam.y, cam.z) - light.points[i];
			const IntVector3 side = light.sides[i];
			// nobody sees the light on a wall from behind
			const bool visible = side.x * way.x + side.y * way.y + side.z * way.z > 0.f;
			const float seen = atmosphere.GetSeenLight(sqrtf(way.x * way.x + way.y * way.y));
			corners[i] = {v.x, v.y, v.z, visible ? light.bright[i] * strength * seen : 0.f, 0.f};
		}

		const ViewClipper clipper(cam, 0.1f);
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;
		auto add = [&](int a, int b, int c, bool fold) {
			Corner polygon[MaxClipped] = {corners[a], corners[b], corners[c]};
			if (polygon[0].u + polygon[1].u + polygon[2].u <= 0.f)
				return;
			const int n = clipper.Clip(polygon, 3);
			SolidVertex projected[MaxClipped];
			for (int i = 0; i < n; i++) {
				const Corner &p = polygon[i];
				const float q = 1.f / p.ahead;
				const float closer = p.ahead - std::min(p.ahead * LiftPart, MostLift);
				uint32_t color = 0x80000000U;
				for (int k = 0; k < 3; k++)
					color |= static_cast<uint32_t>(std::min(p.u * beam.color[k] * (128.f / 255.f), 255.f))
					         << (k * 8);
				projected[i] = {ViewW * 0.5f + p.right * q * scaleX, ViewH * 0.5f + p.down * q * scaleY,
				                std::min(WorldDepth / closer, 1.f), color};
			}
			// Between a wall and the ground in front of it, triangles hang in the air. Leave out
			// what one sees from behind or from the side, or it would be bright lines. At night, there
			// would be black ones instead. So those from the side stay, but only half as bright if they
			// belong to a fold, because then there is more light behind them.
			float area = 0.f, length = 0.f;
			for (int i = 0; i < n; i++) {
				const SolidVertex &p = projected[i], &q = projected[(i + 1) % n];
				area += q.x * p.y - p.x * q.y;
				length = std::max(length, fabsf(q.x - p.x) + fabsf(q.y - p.y));
			}
			if (area < length * 6.f) {
				if (!atmosphere.IsNight() || area <= 0.f)
					return;
				// a quarter of the light, as the picture shows its square root
				for (int i = 0; i < n && fold; i++)
					projected[i].color = 0x80000000U | (projected[i].color >> 2 & 0x3f3f3fU);
			}
			for (int i = 2; i < n; i++) {
				triangles.push_back(projected[0]);
				triangles.push_back(projected[i - 1]);
				triangles.push_back(projected[i]);
			}
		};
		/** Twice the area on the screen, or less than 0 if one sees it from behind. */
		auto area = [&](int a, int b, int c) {
			const Corner *polygon[] = {&corners[a], &corners[b], &corners[c]};
			float sum = 0.f;
			for (int i = 0; i < 3; i++) {
				const Corner &p = *polygon[i], &q = *polygon[(i + 1) % 3];
				sum += (q.right * p.down - p.right * q.down) / (p.ahead * q.ahead);
			}
			return sum * scaleX * scaleY;
		};
		for (int i = 0; i < NumRays; i++) {
			const int next = (i + 1) % NumRays;
			add(0, 1 + i, 1 + next, false);
			for (int ring = 1; ring < NumRings; ring++) {
				const int inside = 1 + (ring - 1) * NumRays, outside = inside + NumRays;
				const int a = inside + i, b = outside + i, c = outside + next, d = inside + next;
				// Both ways to cut this into two are good, unless one makes a fold, where the light
				// would lie on itself.
				const bool ahead = std::min(std::min(corners[a].ahead, corners[b].ahead),
				                            std::min(corners[c].ahead, corners[d].ahead)) > 0.1f;
				const float usual = ahead ? std::min(area(a, b, d), area(d, b, c)) : 0.f;
				const float other = usual < 0.f ? std::min(area(a, b, c), area(a, c, d)) : usual;
				const bool fold = other < 0.f;
				if (other > usual) {
					add(a, b, c, fold);
					add(a, c, d, fold);
				} else {
					add(a, b, d, fold);
					add(d, b, c, fold);
				}
			}
		}
	}

	/** `FlashlightGlare`, for daylight. */
	void Flashlights::DrawLamp(Gfx &gfx, const Camera &cam, Light &light, const Beam &beam,
	                           const Standing &standing, const Atmosphere &atmosphere, Vector3 lamp,
	                           Vector3 front, float dt) {
		const Vector3 v = cam.ToView(lamp);
		const Vector3 way = MakeVector3(cam.x, cam.y, cam.z) - lamp;
		const float distance = way.GetLength();
		const float facing = distance > 0.1f ? Vector3::Dot(way, front) / distance : 0.f;
		if (v.z < 0.2f || facing <= 0.f || !beam.reach || !beam.cone)
			return;

		const GameMap::RayCastResult wall = FindWall(*standing.world.GetMap(), lamp, way);
		// Nobody may be given away by a lamp that one cannot see.
		const bool visible =
		  (!wall.hit || (wall.hitPos - lamp).GetPoweredLength() >= way.GetPoweredLength()) &&
		  !standing.bodies.IsInWay(standing.world, standing.corpses, lamp,
		                           MakeVector3(cam.x, cam.y, cam.z), standing.viewer, light.player);
		light.shown += ((visible ? 1.f : 0.f) - light.shown) * (1.f - expf(dt * -30.f));

		const float reaches = distance / beam.reach;
		const float received = (1.f - expf(light.age * -5.f)) * light.shown *
		                       atmosphere.GetFog(sqrtf(way.x * way.x + way.y * way.y)).g /
		                       (1.f + reaches * reaches);
		// how far inside the beam the eye is
		const float off = std::min(acosf(std::min(facing, 1.f)) / (ConeAngle(beam) * 0.5f), 1.f);
		const float inside = 1.f - off * off * (3.f - 2.f * off);

		float x, y;
		cam.ViewToScreen(v, x, y);
		// a wide glow in the beam's colour, and a core that is too bright for one
		struct {
			float radius, inside, outside, white, strength;
		} const layers[] = {{0.22f, inside * sqrtf(inside), 0.05f, 0.2f, 0.15f},
		                    {0.07f, inside * sqrtf(inside), 0.05f, 0.2f, 0.7f},
		                    {0.025f, inside, 0.2f, 1.f, 1.f}};
		for (const auto &layer : layers) {
			const float spread = sqrtf(received * (layer.inside + layer.outside * facing));
			if (spread < 0.04f)
				continue;
			const float size = layer.radius * spread * ViewH;
			// round on the screen, whatever its shape
			const float w = size * (ViewW / ViewH) * (cam.tanY / cam.tanX);
			if (x < -w || y < -size || x > ViewW + w || y > ViewH + size)
				continue;
			uint32_t color = 0x80000000U;
			for (int k = 0; k < 3; k++) {
				const float part = beam.color[k] / 255.f;
				color |= static_cast<uint32_t>((part + (1.f - part) * layer.white) *
				                               std::min(spread, 1.f) * layer.strength * 128.f)
				         << (k * 8);
			}
			const float xy[8] = {x - w, y - size, x + w, y - size, x - w, y + size, x + w, y + size};
			gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h, color, true);
		}
	}

	void Flashlights::AddTriangles(std::vector<SolidVertex> &triangles, const Camera &cam,
	                               World &world, const Atmosphere &atmosphere, int hidden,
	                               bool canHideLight) {
		places.clear();
		if (lights.empty())
			return;
		const GameMap &map = *world.GetMap();
		const Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);

		for (std::size_t i = 0; i < lights.size(); i++) {
			const Light &light = lights[i];
			auto player = world.GetPlayer(static_cast<unsigned int>(light.player));
			if (light.player == hidden || light.dark || !player || !player->IsAlive() ||
			    player->IsSpectator())
				continue;
			const Vector3 front = player->GetSmoothFront();
			const Vector3 lamp = player->GetEye() + front * LampAhead + MakeVector3(0, 0, -LampUp);
			const IntVector3 block = lamp.Floor();
			if (map.IsSolidWrapped(block.x, block.y, block.z))
				continue; // the face is in a wall
			places.push_back({static_cast<int>(i), light.player, (lamp - eye).GetLength(), lamp, front});
		}
		const int count = static_cast<int>(places.size());
		const int nearest = std::min<int>(count, MostBeams);
		std::partial_sort(places.begin(), places.begin() + nearest, places.end(),
		                  [](const Place &a, const Place &b) { return a.distance < b.distance; });

		// Rays take time, so most lights keep what they have measured for a few frames.
		int start = 0;
		for (int i = 0; i < nearest; i++)
			if (lights[places[i].light].player == lastMeasured)
				start = i + 1;
		for (int i = 0, done = 0; i < nearest; i++) {
			const Place &place = places[(start + i) % nearest];
			Light &light = lights[place.light];
			if (light.measured && done >= MeasuredPerFrame)
				continue;
			Measure(light, GetBeam(light.player), map, place.lamp, place.front);
			if (done++ < MeasuredPerFrame)
				lastMeasured = light.player;
		}

		for (int i = 0; i < nearest; i++) {
			const Light &light = lights[places[i].light];
			if (light.bright[light.brightest] <= 0.f)
				continue;
			if (!canHideLight) {
				// all or nothing
				const Vector3 way = light.points[light.brightest] - eye;
				const GameMap::RayCastResult wall = FindWall(map, eye, way);
				if (wall.hit && (wall.hitPos - eye).GetLength() < way.GetLength() - MostLift)
					continue;
			}
			// The GS multiplies the picture with one light after the other. Those that shine on
			// the same place get weaker, so that it is as if they were added.
			constexpr float Near = 10.f;
			float together = 1.f;
			for (int j = 0; j < nearest; j++) {
				const Light &other = lights[places[j].light];
				const Vector3 apart = other.points[other.brightest] - light.points[light.brightest];
				if (j != i && other.bright[other.brightest] > 0.f)
					together += std::max(1.f - apart.GetLength() / Near, 0.f);
			}
			const float most = Strength * light.bright[light.brightest];
			AddTriangles(triangles, light, GetBeam(light.player), cam, atmosphere,
			             Strength * (powf(1.f + together * most, 1.f / together) - 1.f) / most);
		}
	}

	Vector3 Flashlights::LightAt(const Beam &beam, Vector3 lamp, Vector3 front, Vector3 position) {
		const Vector3 nothing = MakeVector3(0.f, 0.f, 0.f);
		const Vector3 way = position - lamp;
		const float ahead = Vector3::Dot(way, front), powered = way.GetPoweredLength();
		if (ahead <= 0.f || powered >= static_cast<float>(beam.reach) * beam.reach)
			return nothing;
		const float edge = std::min(tanf(ConeAngle(beam) * 0.5f), 4.f);
		const float beside =
		  sqrtf(std::max(powered - ahead * ahead, 0.f)) / std::max(ahead * edge, .01f);
		if (beside >= RingRadius[2])
			return nothing;
		float bright = RingBrightness[0];
		for (int ring = 1; ring < NumRings; ring++)
			if (beside > RingRadius[ring - 1])
				bright = RingBrightness[ring - 1] + (RingBrightness[ring] - RingBrightness[ring - 1]) *
				                                      (beside - RingRadius[ring - 1]) /
				                                      (RingRadius[ring] - RingRadius[ring - 1]);
		const float left = 1.f - sqrtf(powered) / beam.reach;
		return MakeVector3(beam.color[0], beam.color[1], beam.color[2]) *
		       (Strength * bright * left * left / 255.f);
	}

	Vector3 Flashlights::LightAt(const GameMap &map, Vector3 position) const {
		Vector3 sum = MakeVector3(0.f, 0.f, 0.f);
		for (const Place &place : places) {
			const Vector3 light = LightAt(GetBeam(place.player), place.lamp, place.front, position);
			// not through walls
			if (light.x + light.y + light.z > .01f && !FindWall(map, place.lamp, position - place.lamp).hit)
				sum += light;
		}
		return sum;
	}

	void Flashlights::DrawLamps(Gfx &gfx, const Camera &cam, const Standing &standing,
	                            const Atmosphere &atmosphere) {
		const float dt = sinceDrawn;
		sinceDrawn = 0.f;
		for (const Place &place : places) {
			Light &light = lights[place.light];
			DrawLamp(gfx, cam, light, GetBeam(light.player), standing, atmosphere, place.lamp,
			         place.front, dt);
		}
	}
} // namespace ps2
