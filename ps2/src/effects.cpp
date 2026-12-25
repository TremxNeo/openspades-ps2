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
		uint32_t WithAlpha(uint32_t color, float alpha) {
			return (color & 0xffffff) | (static_cast<uint32_t>(alpha * 128.f) << 24);
		}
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
		fragments.reserve(MaxFragments);
		smoke.reserve(MaxSmoke);
		lastEye = MakeVector3(0, 0, 0);
	}
	Effects::~Effects() {}

	void Effects::Clear() {
		fragments.clear();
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

	void Effects::AddFragment(const Fragment &f) {
		if (fragments.size() < MaxFragments) {
			fragments.push_back(f);
		} else {
			oldestFragment = (oldestFragment + 1) % MaxFragments;
			fragments[oldestFragment] = f;
		}
	}
	void Effects::AddSmoke(const Smoke &s) {
		if (smoke.size() < MaxSmoke)
			smoke.push_back(s);
	}

	void Effects::BlockFragments(Vector3 origin, uint32_t color) {
		if ((origin - lastEye).GetLength() > MaxDistance)
			return;
		for (int i = 0; i < 7; i++) {
			Fragment f;
			f.position = origin;
			f.velocity = RandomDirection() * 7.f;
			f.radius = RandomRadius(0.2f, 0.1f) * 0.5f;
			f.timeLeft = 2.f;
			f.damp = 1.f;
			f.gravity = .9f;
			f.color = color;
			AddFragment(f);
		}
	}

	void Effects::BlockDestroyFragments(IntVector3 block, uint32_t color) {
		const Vector3 origin = MakeVector3(block.x + .5f, block.y + .5f, block.z + .5f);
		if ((origin - lastEye).GetLength() > MaxDistance)
			return;
		for (int i = 0; i < 8; i++) {
			Fragment f;
			f.position = origin;
			f.velocity = RandomDirection() * 7.f;
			f.radius = RandomRadius(0.3f, 0.2f) * 0.5f;
			f.timeLeft = 2.f;
			f.damp = 1.f;
			f.gravity = 1.f;
			f.color = color;
			AddFragment(f);
		}
	}

	void Effects::Explosion(Vector3 origin) {
		const float distance = (origin - lastEye).GetLength();
		if (distance > 170.f)
			return;
		vibration = std::min(vibration + 2.f / (distance + 5.f), 0.4f);

		for (int i = 0; i < 28; i++) {
			const Vector3 dir = RandomDirection();
			Fragment f;
			f.position = origin + dir * .2f;
			f.velocity = dir * 20.f;
			f.radius = RandomRadius(0.1f, 0.2f) * 0.6f;
			f.timeLeft = 2.5f + SampleRandomFloat() * 1.5f;
			f.damp = .1f + f.radius * 3.f;
			f.gravity = 1.f;
			f.color = RGBA(3, 8, 0);
			AddFragment(f);
		}
		Smoke s;
		s.position = origin;
		s.age = 0.f;
		s.glow = false;
		s.growthDamp = .2f;
		for (int i = 0; i < 6; i++) {
			s.velocity = RandomDirection() * 2.f;
			s.velocity.z *= 0.4f;
			s.radius = RandomRadius(.8f, .6f);
			s.growth = 1.f;
			s.lifeTime = 1.2f + SampleRandomFloat() * 1.2f;
			s.fadeTime = s.lifeTime;
			s.r = s.g = s.b = .55f + SampleRandomFloat() * 0.1f;
			s.opacity = .5f;
			AddSmoke(s);
		}
		s.glow = true;
		for (int i = 0; i < 4; i++) {
			s.velocity = RandomDirection() * 6.f;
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
		s.growthDamp = .2f;
		s.r = s.g = s.b = .9f;
		s.opacity = .4f;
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
		for (int i = 0; i < 8; i++) {
			Fragment f;
			f.position = origin;
			f.velocity = RandomDirection() * 10.f;
			f.radius = RandomRadius(0.1f, 0.2f) * 0.6f;
			f.timeLeft = 2.f;
			f.damp = 1.f;
			f.gravity = .7f;
			f.color = RGBA(128, 5, 10);
			AddFragment(f);
		}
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
		const int every = f.numBlocks / 48 + 1;
		int n = 0;
		for (int x = 0; x < voxels.GetWidth(); x++)
			for (int y = 0; y < voxels.GetHeight(); y++)
				for (int z = 0; z < voxels.GetDepth(); z++) {
					if (!voxels.IsSolid(x, y, z) || n++ % every)
						continue;
					Fragment p;
					p.position =
					  (toWorld * MakeVector3((float)x, (float)y, (float)z)).GetXYZ();
					p.velocity = RandomDirection() * 8.f;
					p.radius = RandomRadius(0.3f, 0.1f);
					p.timeLeft = 2.f;
					p.damp = .6f;
					p.gravity = 1.f;
					p.color = voxels.GetColor(x, y, z);
					for (int i = 0; i < (f.numBlocks < 16 ? 4 : 2); i++) {
						AddFragment(p);
						p.velocity = RandomDirection() * 8.f;
					}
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

		for (std::size_t i = 0; i < fragments.size();) {
			Fragment &f = fragments[i];
			f.timeLeft -= dt;
			if (f.timeLeft <= 0.f) {
				f = fragments.back();
				fragments.pop_back();
				continue;
			}
			i++;

			const Vector3 last = f.position;
			f.position += f.velocity * dt;
			f.velocity.z += 32.f * dt * f.gravity;
			const IntVector3 cell = f.position.Floor();
			if (map.ClipWorld(cell.x, cell.y, cell.z)) {
				const IntVector3 from = last.Floor();
				if (cell.z != from.z && ((cell.x == from.x && cell.y == from.y) ||
				                         !map.ClipWorld(cell.x, cell.y, from.z)))
					f.velocity.z = -f.velocity.z;
				else if (cell.x != from.x && ((cell.y == from.y && cell.z == from.z) ||
				                              !map.ClipWorld(from.x, cell.y, cell.z)))
					f.velocity.x = -f.velocity.x;
				else if (cell.y != from.y && ((cell.x == from.x && cell.z == from.z) ||
				                              !map.ClipWorld(cell.x, from.y, cell.z)))
					f.velocity.y = -f.velocity.y;
				f.velocity *= .36f;
				f.position = last;
			}
			if (f.damp != 1.f)
				f.velocity *= 1.f - (1.f - f.damp) * dt; // close to pow(damp, dt)
		}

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
			s.growth *= powf(s.growthDamp, dt);
		}
	}

	void Effects::DrawSolid(ModelRenderer &renderer, const Camera &cam) {
		lastEye = MakeVector3(cam.x, cam.y, cam.z);
		for (const auto &f : falling) {
			renderer.SetLight(surface.LightAt(f->matrix.GetOrigin()));
			renderer.Add(*f->model, f->matrix);
		}
		for (const Fragment &f : fragments) {
			const Vector3 v = cam.ToView(f.position);
			if (v.z < 0.2f || fabsf(v.x) > v.z * cam.tanX * 1.2f ||
			    fabsf(v.y) > v.z * cam.tanY * 1.2f)
				continue;
			renderer.SetLight(surface.LightAt(f.position));
			renderer.AddDot(f.position, f.radius * 2.f,
			                WithAlpha(f.color, std::min(f.timeLeft, 1.f)));
		}
	}

	void Effects::DrawTrails(ModelRenderer &renderer) {
		for (Trail &t : trails) {
			t.shown = true;
			const float end = std::min(t.position + t.speed / 30.f, t.length);
			renderer.AddLine(t.from + t.direction * std::min(t.position, t.length),
			                 t.from + t.direction * end, 1.5f, RGBA(255, 180, 80, 0x60));
		}
	}

	void Effects::DrawSmoke(Gfx &gfx, const Camera &cam, const Atmosphere &atmosphere) const {
		for (const Smoke &s : smoke) {
			const Vector3 v = cam.ToView(s.position);
			if (v.z < 0.5f || !IsVisible(lastEye, s.position))
				continue;
			float x, y;
			cam.ViewToScreen(v, x, y);
			const float size = std::min(s.radius / v.z, 1.2f);
			const float w = size * (ViewW * 0.5f) / cam.tanX, h = size * (ViewH * 0.5f) / cam.tanY;
			if (x < -w || y < -h || x > ViewW + w || y > ViewH + h)
				continue;
			const float alpha =
			  s.opacity * std::min(1.f, (s.lifeTime - s.age) / s.fadeTime);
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
