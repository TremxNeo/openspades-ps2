// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// After `Sources/Client/Client_LocalEnts.cpp`, `ParticleSpriteEntity.cpp` and
// `FallingBlock.cpp`.

#include "effects.h"

#include <algorithm>
#include <climits>
#include <cmath>

#include <Core/VoxelModel.h>

using spades::Handle;
using spades::IntVector3;
using spades::MakeVector3;
using spades::Matrix4;
using spades::SampleRandomFloat;
using spades::Vector3;
using spades::VoxelModel;

namespace ps2 {
	namespace {
		constexpr float MaxDistance = 100.f;

		Vector3 RandomDirection() {
			const float x = SampleRandomFloat() - SampleRandomFloat();
			const float y = SampleRandomFloat() - SampleRandomFloat();
			const float z = SampleRandomFloat() - SampleRandomFloat();
			return MakeVector3(x, y, z);
		}
		float RandomRadius(float base, float extra) {
			return base + SampleRandomFloat() * SampleRandomFloat() * extra;
		}
		/** Closer than this, there is more to see. */
		constexpr float NearDistance = 48.f;
	} // namespace

	struct Effects::FallingBlock {
		Handle<VoxelModel> voxels;
		std::unique_ptr<Model> model;
		Matrix4 matrix;
		int numBlocks;
		float time = 0.f;
	};

	Effects::Effects(spades::client::GameMap &map, const SurfaceMap &surface)
	    : map(map), surface(surface) {
		smoke.reserve(MaxSmoke);
		lastEye = MakeVector3(0, 0, 0);
	}
	Effects::~Effects() {}

	void Effects::Clear() {
		numFragments = 0;
		isGone = false;
		smoke.clear();
		trails.clear();
		falling.clear();
		vibration = 0.f;
	}

	bool Effects::IsVisible(Vector3 eye, Vector3 point) const {
		// one column of blocks at a time
		const Vector3 d = point - eye;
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
				const uint32_t cell = surface.At(x, y);
				const float z0 = eye.z + d.z * t, z1 = eye.z + d.z * std::min(leave, 1.f);
				const int low = static_cast<int>(floorf(std::max(z0, z1)));
				if (low >= SurfaceMap::Top(cell)) {
					if (!(cell & SurfaceMap::Complex))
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

	void Effects::Light(Dot &f) const {
		const Vector3 light = surface.LightAt(MakeVector3(f.x, f.y, f.z));
		f.r = static_cast<float>(f.color & 0xff) * light.x;
		f.g = static_cast<float>((f.color >> 8) & 0xff) * light.y;
		f.b = static_cast<float>((f.color >> 16) & 0xff) * light.z;
	}

	Dot &Effects::AddFragment(Vector3 position, uint32_t color) {
		if (numFragments < MaxFragments)
			numFragments++;
		else
			oldestFragment = (oldestFragment + 1) % MaxFragments;
		Dot &f = fragments[numFragments < MaxFragments ? numFragments - 1 : oldestFragment];
		f.x = position.x;
		f.y = position.y;
		f.z = position.z;
		f.color = color;
		Light(f);
		return f;
	}

	void Effects::Throw(const Shower &shower, Vector3 origin, uint32_t color, Vector3 towards) {
		for (int i = 0; i < shower.count; i++) {
			const Vector3 dir = RandomDirection() + towards * 0.5f;
			Dot &f = AddFragment(origin + dir * 0.1f, color);
			f.velocityX = dir.x * shower.speed;
			f.velocityY = dir.y * shower.speed;
			f.velocityZ = dir.z * shower.speed;
			f.radius = RandomRadius(shower.radius, shower.moreRadius);
			f.timeLeft = shower.time + SampleRandomFloat() * shower.moreTime;
			f.gravity = shower.gravity;
			f.drag = std::max(shower.drag - shower.lessDrag * f.radius, 0.f);
		}
	}

	Vector3 Effects::GetWayOut(Vector3 origin) const {
		const IntVector3 p = origin.Floor();
		if (map.ClipWorld(p.x, p.y, p.z))
			return MakeVector3(0, 0, 0);
		auto wall = [&](int x, int y, int z) {
			return map.ClipWorld(p.x + x, p.y + y, p.z + z) ? 1.f : 0.f;
		};
		return MakeVector3(wall(-1, 0, 0) - wall(1, 0, 0), wall(0, -1, 0) - wall(0, 1, 0),
		                   wall(0, 0, -1) - wall(0, 0, 1));
	}

	void Effects::EnterBlock(Dot &f, float dt) {
		const Vector3 last = MakeVector3(f.x, f.y, f.z);
		Vector3 velocity = MakeVector3(f.velocityX, f.velocityY, f.velocityZ);
		Vector3 position = last + velocity * dt;
		velocity.z += 32.f * dt * f.gravity;
		const IntVector3 cell = position.Floor();
		if (map.ClipWorld(cell.x, cell.y, cell.z)) {
			const IntVector3 from = last.Floor();
			if (cell.z != from.z && ((cell.x == from.x && cell.y == from.y) ||
			                         !map.ClipWorld(cell.x, cell.y, from.z))) {
				velocity.z = -velocity.z;
				// Almost all of them end up on the ground, where there is nothing to do anymore.
				if (velocity.z < 0.f && velocity.GetPoweredLength() < 2.f) {
					velocity = MakeVector3(0, 0, 0);
					f.gravity = 0.f;
				}
			} else if (cell.x != from.x && ((cell.y == from.y && cell.z == from.z) ||
			                                !map.ClipWorld(from.x, cell.y, cell.z)))
				velocity.x = -velocity.x;
			else if (cell.y != from.y && ((cell.x == from.x && cell.z == from.z) ||
			                              !map.ClipWorld(cell.x, from.y, cell.z)))
				velocity.y = -velocity.y;
			velocity *= .36f;
			position = last;
		}
		velocity *= 1.f - f.drag * dt; // close to pow(1 - drag, dt)
		f.x = position.x;
		f.y = position.y;
		f.z = position.z;
		f.velocityX = velocity.x;
		f.velocityY = velocity.y;
		f.velocityZ = velocity.z;
		f.timeLeft -= dt;
		Light(f);
	}

	void Effects::AddSmoke(const Smoke &s) {
		if (smoke.size() < MaxSmoke)
			smoke.push_back(s);
	}

	void Effects::Dust(Vector3 origin, uint32_t color, float radius, float time) {
		Smoke s;
		s.position = origin;
		s.velocity = RandomDirection() * 0.7f;
		s.radius = RandomRadius(radius, 0.2f);
		s.growth = 0.8f;
		s.growthDrag = 0.f;
		s.age = 0.f;
		s.lifeTime = s.fadeTime = time + SampleRandomFloat() * time;
		s.appearTime = 0.06f;
		// a little paler than what it comes from
		s.r = static_cast<float>(color & 0xff) / 255.f * 0.8f + 0.2f;
		s.g = static_cast<float>((color >> 8) & 0xff) / 255.f * 0.8f + 0.2f;
		s.b = static_cast<float>((color >> 16) & 0xff) / 255.f * 0.8f + 0.2f;
		s.opacity = 0.3f;
		s.glow = false;
		AddSmoke(s);
	}

	void Effects::BlockFragments(Vector3 origin, uint32_t color) {
		const float distance = (origin - lastEye).GetLength();
		if (distance > MaxDistance)
			return;
		const Vector3 out = GetWayOut(origin);
		Throw({7, 7.f, .1f, .05f, 2.f, 0.f, .9f}, origin, color, out);
		if (distance > NearDistance)
			return;
		Throw({8, 11.f, .04f, .06f, 2.f, 0.f, .9f}, origin, color, out);
		for (int i = 0; i < 2; i++)
			Dust(origin, color, 0.5f, 0.3f);
	}

	void Effects::BlockDestroyFragments(IntVector3 block, uint32_t color, Vector3 towards) {
		const Vector3 origin = MakeVector3(block.x + .5f, block.y + .5f, block.z + .5f);
		const float distance = (origin - lastEye).GetLength();
		if (distance > MaxDistance)
			return;
		// what lay on it falls again
		const Vector3 around = MakeVector3(1.6f, 1.6f, 1.6f);
		if (!isGone)
			gone = spades::AABB3(origin, origin);
		isGone = true;
		gone += origin - around;
		gone += origin + around;
		Throw({8, 7.f, .15f, .1f, 2.f, 0.5f, 1.f}, origin, color, towards);
		if (distance > NearDistance)
			return;
		Throw({8, 9.f, .05f, .08f, 2.f, 1.f, 1.f}, origin, color, towards);
		Dust(origin, color, 0.7f, 0.4f);
	}

	void Effects::Explosion(Vector3 origin) {
		const float distance = (origin - lastEye).GetLength();
		if (distance > 170.f)
			return;
		vibration = std::min(vibration + 2.f / (distance + 5.f), 0.4f);

		const Vector3 out = GetWayOut(origin);
		Throw({distance > NearDistance ? 32 : 64, 20.f, .06f, .12f, 2.5f, 1.5f, 1.f, .9f, 3.f},
		      origin, RGBA(3, 8, 0), out);
		Smoke s;
		s.position = origin;
		s.age = 0.f;
		s.glow = false;
		s.growthDrag = 1.6f;
		// quick smoke, and then some that stays
		for (int i = 0; i < 6; i++) {
			s.velocity = RandomDirection() * 2.f + out;
			s.velocity.z *= 0.4f;
			s.radius = RandomRadius(.8f, .6f);
			s.growth = 2.f;
			s.lifeTime = s.fadeTime = 1.2f + SampleRandomFloat() * 1.2f;
			s.appearTime = 0.f;
			s.r = s.g = s.b = .55f + SampleRandomFloat() * 0.1f;
			s.opacity = .5f;
			AddSmoke(s);
		}
		for (int i = 0; i < 8; i++) {
			s.velocity = RandomDirection() * 2.f;
			s.velocity.z *= 0.2f;
			s.radius = RandomRadius(1.5f, .8f);
			s.growth = .4f;
			s.lifeTime = s.fadeTime = 2.f + SampleRandomFloat() * 3.f;
			s.appearTime = .1f;
			s.r = s.g = s.b = .4f + SampleRandomFloat() * 0.1f;
			s.opacity = .25f;
			AddSmoke(s);
		}
		s.glow = true;
		s.appearTime = 0.f;
		for (int i = 0; i < 4; i++) {
			s.velocity = (RandomDirection() + out) * 6.f;
			s.radius = RandomRadius(.7f, .6f);
			s.growth = 6.f;
			s.lifeTime = .18f + SampleRandomFloat() * .1f;
			s.fadeTime = s.lifeTime;
			s.r = 1.f;
			s.g = .7f;
			s.b = .4f;
			s.opacity = 1.f;
			AddSmoke(s);
		}
	}

	void Effects::Splash(Vector3 origin) {
		if ((origin - lastEye).GetLength() > MaxDistance)
			return;
		Smoke s;
		s.age = 0.f;
		s.glow = false;
		s.growthDrag = 1.6f;
		s.r = s.g = s.b = .9f;
		s.opacity = .4f;
		s.appearTime = 0.f;
		for (int i = 0; i < 6; i++) {
			s.position = origin;
			s.velocity = RandomDirection() * 2.f;
			s.velocity.z = -4.f - SampleRandomFloat() * 5.f;
			s.radius = RandomRadius(.6f, .6f);
			s.growth = 2.f;
			s.lifeTime = .5f + SampleRandomFloat() * .4f;
			s.fadeTime = s.lifeTime;
			AddSmoke(s);
		}
	}

	void Effects::Blood(Vector3 origin) {
		if ((origin - lastEye).GetLength() > MaxDistance)
			return;
		Throw({12, 10.f, .06f, .12f, 2.f, 0.f, .7f}, origin, RGBA(128, 5, 10));
	}

	void Effects::Tracer(Vector3 from, Vector3 to, float speed) {
		Trail t;
		t.from = from;
		t.length = (to - from).GetLength();
		if (t.length < 1.f || trails.size() >= MaxTrails)
			return;
		t.direction = (to - from) / t.length;
		t.speed = speed;
		// not all of them where they would be at the start of a frame
		t.position = SampleRandomFloat() * speed / 60.f;
		t.shown = false;
		trails.push_back(t);
	}

	void Effects::Fall(const std::vector<IntVector3> &blocks) {
		if (blocks.empty())
			return;

		IntVector3 lo = blocks[0], hi = blocks[0];
		Vector3 sum = MakeVector3(0, 0, 0);
		for (const IntVector3 &v : blocks) {
			lo = IntVector3::Make(std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z));
			hi = IntVector3::Make(std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z));
			sum += MakeVector3(v);
		}
		const IntVector3 size = hi - lo + IntVector3::Make(1, 1, 1);
		const Vector3 center = sum / static_cast<float>(blocks.size());
		if ((center - lastEye).GetLength() > MaxDistance)
			return;
		if (size.x > 96 || size.y > 96 || falling.size() >= 4) {
			// too much to build a model of
			for (std::size_t i = 0; i < blocks.size(); i += blocks.size() / 12 + 1)
				BlockDestroyFragments(blocks[i],
				                      map.GetColor(blocks[i].x, blocks[i].y, blocks[i].z));
			return;
		}

		std::unique_ptr<FallingBlock> f(new FallingBlock());
		f->numBlocks = static_cast<int>(blocks.size());
		f->voxels = Handle<VoxelModel>::New(size.x, size.y, size.z);
		for (const IntVector3 &v : blocks) {
			// black would mean "custom colour"
			const uint32_t color =
			  std::max<uint32_t>(map.GetColor(v.x, v.y, v.z) & 0xffffffU, 1U);
			f->voxels->SetSolid(v.x - lo.x, v.y - lo.y, v.z - lo.z, color);
		}
		// turn around the centre of gravity
		const Vector3 origin = MakeVector3(lo) - center;
		f->voxels->SetOrigin(origin);
		f->model.reset(new Model(*f->voxels));
		f->matrix = Matrix4::Translate(center + .5f);
		falling.push_back(std::move(f));
	}

	bool Effects::UpdateFalling(FallingBlock &f, float dt) {
		f.time += dt;
		const Vector3 origin = f.matrix.GetOrigin();
		if (f.time <= 1.f && !map.ClipBox(origin.x, origin.y, origin.z)) {
			f.matrix = Matrix4::Translate(0.f, 0.f, f.time * dt * 4.f) * f.matrix *
			           Matrix4::Rotate(MakeVector3(1.f, 1.f, 0.f), f.time * 1.4f * dt);
			return true;
		}

		// break up
		const float distance = (lastEye - origin).GetLength();
		vibration = std::min(vibration + f.numBlocks / 100.f / (distance + 5.f), 0.4f);
		const VoxelModel &voxels = *f.voxels;
		const Matrix4 toWorld = f.matrix * Matrix4::Translate(voxels.GetOrigin());
		const int every = f.numBlocks / 96 + 1;
		int n = 0;
		for (int x = 0; x < voxels.GetWidth(); x++)
			for (int y = 0; y < voxels.GetHeight(); y++)
				for (int z = 0; z < voxels.GetDepth(); z++) {
					if (!voxels.IsSolid(x, y, z) || n++ % every)
						continue;
					const Vector3 at = (toWorld * MakeVector3((float)x, (float)y, (float)z)).GetXYZ();
					Throw({f.numBlocks < 128 ? 4 : 3, 8.f, .2f, .2f, 2.f, 1.f, 1.f, .4f}, at,
					      voxels.GetColor(x, y, z));
					if (n % 8 == 0)
						Dust(at, voxels.GetColor(x, y, z), 1.f, .6f);
				}
		return false;
	}

	void Effects::Update(float dt) {
		vibration = std::max(vibration - dt, 0.f);

		fallen.clear();
		for (std::size_t i = 0; i < falling.size();) {
			if (UpdateFalling(*falling[i], dt)) {
				i++;
			} else {
				fallen.push_back(std::move(falling[i]));
				falling.erase(falling.begin() + i);
			}
		}

		const DotStep step(dt);
		for (int i = 0; i < numFragments;) {
			Dot &f = fragments[i];
			if (isGone && f.gravity == 0.f && gone.Contains(MakeVector3(f.x, f.y, f.z)))
				f.gravity = 1.f;
			if (!MoveDot(f, step))
				EnterBlock(f, dt);
			if (f.timeLeft > 0.f)
				i++;
			else
				f = fragments[--numFragments];
		}
		isGone = false;

		for (std::size_t i = 0; i < trails.size();) {
			Trail &t = trails[i];
			if (t.shown)
				t.position += t.speed * dt;
			if (t.position > t.length) {
				t = trails.back();
				trails.pop_back();
			} else {
				i++;
			}
		}

		for (std::size_t i = 0; i < smoke.size();) {
			Smoke &s = smoke[i];
			s.age += dt;
			if (s.age >= s.lifeTime) {
				s = smoke.back();
				smoke.pop_back();
				continue;
			}
			i++;
			s.position += s.velocity * dt;
			s.radius += s.growth * dt;
			s.growth *= 1.f - s.growthDrag * dt;
		}
	}

	void Effects::DrawFalling(ModelRenderer &renderer, const Camera &cam) {
		lastEye = MakeVector3(cam.x, cam.y, cam.z);
		for (const auto &f : falling) {
			renderer.SetLight(surface.LightAt(f->matrix.GetOrigin()));
			renderer.Add(*f->model, f->matrix);
		}
	}

	void Effects::AddDots(Solids &solids) const {
		solids.dots = fragments;
		solids.dotCount = numFragments;
	}

	void Effects::DrawTrails(ModelRenderer &renderer) {
		for (Trail &t : trails) {
			t.shown = true;
			const float end = std::min(t.position + t.speed / 30.f, t.length);
			renderer.AddLine(t.from + t.direction * std::min(t.position, t.length),
			                 t.from + t.direction * end, 1.5f, RGBA(255, 180, 80, 0x60));
		}
	}

	void Effects::DrawSmoke(Gfx &gfx, const Camera &cam, const Atmosphere &atmosphere) {
		smokeTurn++;
		for (std::size_t i = 0; i < smoke.size(); i++) {
			Smoke &s = smoke[i];
			const Vector3 v = cam.ToView(s.position);
			if (v.z < 0.5f)
				continue;
			// it takes a while to look, so not all of them do in the same picture
			if (s.isNew || ((i + smokeTurn) & 3) == 0)
				s.isVisible = IsVisible(lastEye, s.position);
			s.isNew = false;
			if (!s.isVisible)
				continue;
			float x, y;
			cam.ViewToScreen(v, x, y);
			const float size = std::min(s.radius / v.z, 1.2f);
			const float w = size * (ViewW * 0.5f) / cam.tanX, h = size * (ViewH * 0.5f) / cam.tanY;
			if (x < -w || y < -h || x > ViewW + w || y > ViewH + h)
				continue;
			const float alpha = s.opacity * std::min(1.f, (s.lifeTime - s.age) / s.fadeTime) *
			                    (s.age < s.appearTime ? s.age / s.appearTime : 1.f);
			const Vector3 light =
			  s.glow ? MakeVector3(1.f, 1.f, 1.f) : surface.LightAt(s.position);
			uint32_t color =
			  RGBA(static_cast<uint32_t>(s.r * light.x * 255.f),
			       static_cast<uint32_t>(s.g * light.y * 255.f),
			       static_cast<uint32_t>(s.b * light.z * 255.f), static_cast<uint32_t>(alpha * 128.f));
			if (!s.glow)
				color = atmosphere.Fog(color, sqrtf(v.x * v.x + v.z * v.z));
			// a picture's colours count from 0 to 0x80
			color = (color & 0xff000000U) | ((color >> 1) & 0x7f7f7fU);
			const float xy[8] = {x - w, y - h, x + w, y - h, x - w, y + h, x + w, y + h};
			gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h, color, s.glow);
		}
	}
} // namespace ps2
