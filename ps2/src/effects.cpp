// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// After `Sources/Client/Client_LocalEnts.cpp`, `ParticleSpriteEntity.cpp` and
// `FallingBlock.cpp`.

#include "effects.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <numeric>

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
		constexpr uint32_t WaterColor = RGBA(200, 220, 230);
	} // namespace

	/** A part of something that collapses. */
	struct Effects::Chunk {
		Handle<VoxelModel> voxels;
		std::unique_ptr<Model> model;
		Matrix4 matrix;
		/** `spin` is around an axis of the world, and `twist` is what it gets on its own. */
		Vector3 velocity, spin, twist;
		/** Half its size. */
		Vector3 half;
		int numBlocks;
		/** One in so many blocks becomes a brick, and the others only smaller pieces. */
		int every;
	};

	Effects::Effects(spades::client::GameMap &map, const SurfaceMap &surface)
	    : map(map), surface(surface), bricks(map, surface) {
		smoke.reserve(MaxSmoke);
		lastEye = MakeVector3(0, 0, 0);
	}
	Effects::~Effects() {}

	void Effects::Clear() {
		numFragments = 0;
		bricks.Clear();
		isGone = false;
		smoke.clear();
		trails.clear();
		falling.clear();
		vibration = 0.f;
	}

	void Effects::Light(Dot &f) const {
		const Vector3 light = f.glow != 0.f ? MakeVector3(1.f, 1.f, 1.f)
		                                    : surface.LightAt(MakeVector3(f.x, f.y, f.z));
		f.r = std::min(static_cast<float>(f.color & 0xff) * light.x, 255.f);
		f.g = std::min(static_cast<float>((f.color >> 8) & 0xff) * light.y, 255.f);
		f.b = std::min(static_cast<float>((f.color >> 16) & 0xff) * light.z, 255.f);
	}

	Dot &Effects::AddFragment(Vector3 position, uint32_t color, bool glow) {
		if (numFragments < MaxFragments)
			numFragments++;
		else
			oldestFragment = (oldestFragment + 1) % MaxFragments;
		Dot &f = fragments[numFragments < MaxFragments ? numFragments - 1 : oldestFragment];
		f.x = position.x;
		f.y = position.y;
		f.z = position.z;
		f.color = color;
		f.glow = glow ? 1.f : 0.f;
		Light(f);
		return f;
	}

	void Effects::SetBusy(float seconds) {
		// of the 1/60 s for each picture
		constexpr float Much = .0133f, Fine = .0115f;
		if (seconds > Much)
			plenty = std::max(plenty * .85f, .25f);
		else if (seconds < Fine)
			plenty = std::min(plenty + .01f, 1.f);
	}

	void Effects::Throw(const Shower &shower, Vector3 origin, uint32_t color, Vector3 towards) {
		for (int i = 0; i < Some(shower.count); i++) {
			const Vector3 dir = RandomDirection() + towards * 0.5f;
			Vector3 from = origin + dir * 0.1f;
			if (shower.apart > 0.f) {
				const float out = shower.apart / std::max(sqrtf(dir.x * dir.x + dir.y * dir.y), .01f);
				from += MakeVector3(dir.x * out, dir.y * out, 0.f);
				const IntVector3 cell = from.Floor();
				if (map.ClipWorld(cell.x, cell.y, cell.z))
					continue;
			}
			Dot &f = AddFragment(from, color, shower.glow);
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
		if (cell.z >= 63 && !map.ClipWorld(cell.x, cell.y, 62)) {
			// into the water
			f.timeLeft = 0.f;
			return;
		}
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
		if (distance > NearDistance) {
			Throw({8, 7.f, .15f, .1f, 2.f, 0.5f, 1.f}, origin, color, towards);
			return;
		}
		Throw({3, 7.f, .12f, .08f, 2.f, 0.5f, 1.f}, origin, color, towards);
		for (int i = 0; i < Some(4); i++) {
			const Vector3 dir = RandomDirection() + towards * .5f;
			const auto half = [] { return .09f + SampleRandomFloat() * .1f; };
			bricks.Add(origin + dir * .2f, dir * 6.f, MakeVector3(half(), half(), half()), color,
			           1.8f + SampleRandomFloat());
		}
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
		if (distance < NearDistance)
			Throw({28, 22.f, .02f, .03f, .3f, .6f, 1.f, .8f, 0.f, true}, origin, RGBA(255, 190, 90),
			      out + MakeVector3(0, 0, -.6f));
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

	void Effects::Splash(Vector3 origin, float size, float apart) {
		if ((origin - lastEye).GetLength() > MaxDistance)
			return;
		Smoke s;
		s.age = 0.f;
		s.glow = false;
		s.growthDrag = 1.6f;
		s.r = s.g = s.b = .9f;
		s.opacity = .4f;
		s.appearTime = 0.f;
		const float speed = 2.f + size;
		for (int i = 0; i < 4 + static_cast<int>(size * 2.f); i++) {
			s.position = origin;
			s.velocity = RandomDirection() * speed * .7f;
			s.velocity.z = -speed * (1.f + SampleRandomFloat());
			s.radius = RandomRadius(.25f + size * .2f, .4f);
			s.growth = 1.f + size * .5f;
			s.lifeTime = .4f + SampleRandomFloat() * .4f;
			s.fadeTime = s.lifeTime;
			AddSmoke(s);
		}
		// most of it goes up, in smaller drops if somebody stands in the middle of it
		const float smallest = apart > 0.f ? .02f : .04f, more = apart > 0.f ? .03f : .06f;
		Throw({8 + static_cast<int>(size * 16.f), 3.5f + size * 1.5f, smallest, more, 2.f, 0.f, 1.f, 0.f,
		       0.f, false, apart},
		      origin + MakeVector3(0, 0, -.2f), WaterColor, MakeVector3(0, 0, -3.4f));
	}

	void Effects::Ripple(Vector3 origin) {
		// water comes up, and what falls back into it is gone
		if ((origin - lastEye).GetLength() < NearDistance)
			Throw({5, 2.8f, .03f, .04f, 1.f, 0.f, 1.f, 0.f, 0.f, false, AroundPlayer},
			      origin + MakeVector3(0, 0, -.2f), WaterColor, MakeVector3(0, 0, -3.f));
	}

	bool Effects::IsNear(Vector3 origin) const {
		return (origin - lastEye).GetPoweredLength() < NearDistance * NearDistance;
	}

	void Effects::Sparks(Vector3 origin, Vector3 normal) {
		if (IsNear(origin))
			Throw({6, 11.f, .012f, .012f, .15f, .3f, .8f, 0.f, 0.f, true}, origin, RGBA(255, 205, 110),
			      normal * 1.2f);
	}

	void Effects::EjectCasing(Vector3 origin, spades::client::Player &p, bool isLocal) {
		// with 28 players around, there would soon be nothing else
		constexpr float CasingDistance = 24.f;
		if ((origin - lastEye).GetPoweredLength() > CasingDistance * CasingDistance ||
		    bricks.GetCount() > Bricks::Max * 2 / 3 || SampleRandomFloat() > plenty)
			return;
		const bool isSmg = p.GetWeaponType() == SMG_WEAPON,
		           isShotgun = p.GetWeaponType() == SHOTGUN_WEAPON;
		const Vector3 front = p.GetFront(), right = p.GetRight(), up = p.GetUp();
		Vector3 way = front * .5f + right + up * .2f;
		if (isSmg)
			way += front * (-.6f - SampleRandomFloat() * .2f) + right * (SampleRandomFloat() * .2f - .1f) +
			       up * (SampleRandomFloat() * .2f - .1f);
		if (isShotgun)
			way *= .5f;
		// the size of `Casing.kv6`
		// Right in front of the eye it would fill the picture for a moment.
		const Vector3 flown = isLocal ? way * .25f : MakeVector3(0, 0, 0);
		Brick &b = bricks.Add(origin + flown, way * 10.f + p.GetVelocity() * 32.f,
		                      isShotgun ? MakeVector3(.05f, .09f, .05f)
		                                : MakeVector3(.03f, isSmg ? .06f : .09f, .03f),
		                      isShotgun ? RGBA(150, 20, 12) : RGBA(230, 185, 60), 3.f);
		b.axisX[0] = right.x, b.axisX[1] = right.y, b.axisX[2] = right.z;
		b.axisY[0] = front.x, b.axisY[1] = front.y, b.axisY[2] = front.z;
		b.noise = isShotgun ? 0.f : isSmg ? 1.f : 2.f;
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
		const Vector3 center = sum / static_cast<float>(blocks.size()) + .5f;
		if ((center - lastEye).GetLength() > MaxDistance)
			return;

		// the same way for all of it, as long as it holds together
		const Vector3 spin = MakeVector3(SampleRandomFloat() < .5f ? -.6f : .6f,
		                                 SampleRandomFloat() < .5f ? -.6f : .6f, 0.f);

		// chunks of about 5 blocks, not all of them side by side
		const int room = std::min<int>(MaxChunks - static_cast<int>(falling.size()), 24);
		constexpr int MostParts = 16;
		int side = 5;
		const auto parts = [&](int length) { return (length + side / 2 + side - 1) / side; };
		while (parts(size.x) > MostParts || parts(size.y) > MostParts || parts(size.z) > MostParts)
			side++;
		int across, down;
		const auto getPart = [&](const IntVector3 &v) {
			const int z = (v.z - lo.z) / side, shift = (z & 1) * (side / 2);
			return (z * down + (v.y - lo.y + shift) / side) * across + (v.x - lo.x + shift) / side;
		};
		// where each part ends in `sorted`, and once that is filled, where it starts
		std::vector<int> places;
		for (;; side++) {
			across = parts(size.x);
			down = parts(size.y);
			places.assign(across * down * parts(size.z) + 1, 0);
			for (const IntVector3 &v : blocks)
				places[getPart(v)]++;
			const auto numEmpty = std::count(places.begin(), places.end(), 0);
			if (static_cast<int>(places.size() - numEmpty) <= std::max(room, 1) || side >= 96)
				break;
		}
		std::partial_sum(places.begin(), places.end(), places.begin());
		std::vector<IntVector3> sorted(blocks.size());
		for (const IntVector3 &v : blocks)
			sorted[--places[getPart(v)]] = v;

		const int every = static_cast<int>(blocks.size()) / Some(200) + 1;
		for (std::size_t part = 0; part + 1 < places.size(); part++) {
			const IntVector3 *const chunk = sorted.data() + places[part];
			const IntVector3 *const end = sorted.data() + places[part + 1];
			const int count = static_cast<int>(end - chunk);
			if (!count)
				continue;
			if (falling.size() >= MaxChunks || side >= 96) {
				// too much to build a model of
				for (int i = 0; i < count; i += count / 12 + 1)
					BlockDestroyFragments(chunk[i],
					                      map.GetColor(chunk[i].x, chunk[i].y, chunk[i].z));
				continue;
			}
			IntVector3 low = chunk[0], high = chunk[0];
			for (const IntVector3 *i = chunk; i != end; i++) {
				const IntVector3 &v = *i;
				low = IntVector3::Make(std::min(low.x, v.x), std::min(low.y, v.y), std::min(low.z, v.z));
				high = IntVector3::Make(std::max(high.x, v.x), std::max(high.y, v.y), std::max(high.z, v.z));
			}
			const IntVector3 whole = high - low + IntVector3::Make(1, 1, 1);
			std::unique_ptr<Chunk> c(new Chunk());
			c->numBlocks = count;
			c->every = every;
			c->voxels = Handle<VoxelModel>::New(whole.x, whole.y, whole.z);
			for (const IntVector3 *i = chunk; i != end; i++) {
				const IntVector3 &v = *i;
				// black would mean "custom colour"
				const uint32_t color = std::max<uint32_t>(map.GetColor(v.x, v.y, v.z) & 0xffffffU, 1U);
				c->voxels->SetSolid(v.x - low.x, v.y - low.y, v.z - low.z, color);
			}
			// turn around the middle
			c->half = MakeVector3(whole) * .5f;
			c->voxels->SetOrigin(MakeVector3(.5f, .5f, .5f) - c->half);
			c->model.reset(new Model(*c->voxels));
			const Vector3 middle = MakeVector3(low) + c->half;
			c->matrix = Matrix4::Translate(middle);
			c->spin = spin;
			c->twist = RandomDirection() * 1.6f;
			c->velocity = Vector3::Cross(spin, middle - center);
			c->velocity.z = std::min(c->velocity.z, 0.f) * .3f;
			falling.push_back(std::move(c));
		}
	}

	bool Effects::MoveChunk(Chunk &c, float dt) {
		const Vector3 from = c.matrix.GetOrigin();
		c.velocity.z += 32.f * dt;
		c.spin += c.twist * dt;
		const Vector3 to = from + c.velocity * dt;
		if (to.z > 80.f)
			return false;
		const float angle = c.spin.GetLength() * dt;
		if (angle > 0.f)
			c.matrix = Matrix4::Translate(to) * Matrix4::Rotate(c.spin / (angle / dt), angle) *
			           Matrix4::Translate(from * -1.f) * c.matrix;
		else
			c.matrix = Matrix4::Translate(c.velocity * dt) * c.matrix;

		// its middle, and near its corners, so it does not get stuck where it was
		if (map.ClipWorld(to.x, to.y, to.z))
			return false;
		const Vector3 inside = MakeVector3(std::max(c.half.x - .6f, c.half.x * .5f),
		                                   std::max(c.half.y - .6f, c.half.y * .5f),
		                                   std::max(c.half.z - .6f, c.half.z * .5f));
		for (int i = 0; i < 8; i++) {
			const Vector3 p = (c.matrix * MakeVector3(i & 1 ? inside.x : -inside.x,
			                                          i & 2 ? inside.y : -inside.y,
			                                          i & 4 ? inside.z : -inside.z))
			                    .GetXYZ();
			if (map.ClipWorld(p.x, p.y, p.z))
				return false;
		}
		return true;
	}

	void Effects::Burst(const Chunk &c) {
		const Vector3 center = c.matrix.GetOrigin();
		const float distance = (lastEye - center).GetLength();
		vibration = std::min(vibration + c.numBlocks / 100.f / (distance + 5.f), 0.4f);
		if (distance > MaxDistance)
			return;
		const VoxelModel &voxels = *c.voxels;
		const Matrix4 toWorld = c.matrix * Matrix4::Translate(voxels.GetOrigin());
		const Vector3 axisX = c.matrix.GetAxis(0), axisY = c.matrix.GetAxis(1);
		const float force = 1.5f + fabsf(c.velocity.z) * .22f;
		int n = 0;
		for (int x = 0; x < voxels.GetWidth(); x++)
			for (int y = 0; y < voxels.GetHeight(); y++)
				for (int z = 0; z < voxels.GetDepth(); z++) {
					if (!voxels.IsSolid(x, y, z))
						continue;
					const Vector3 at =
					  (toWorld * MakeVector3((float)x, (float)y, (float)z)).GetXYZ();
					const uint32_t color = voxels.GetColor(x, y, z);
					if (n % c.every == 0 && !map.ClipWorld(at.x, at.y, at.z)) {
						Vector3 away = at - center;
						away = away / (away.GetLength() + 1.f) * force + RandomDirection() * force * .6f;
						away.z = -fabsf(away.z) * .7f;
						// what is above still comes down
						away += c.velocity * .25f;
						const float half = .2f + SampleRandomFloat() * .2f;
						Brick &b = bricks.Add(at, away,
						                      MakeVector3(half, half * (.6f + SampleRandomFloat() * .4f),
						                                  half * (.6f + SampleRandomFloat() * .4f)),
						                      color, 2.2f + SampleRandomFloat() * 1.6f);
						b.axisX[0] = axisX.x, b.axisX[1] = axisX.y, b.axisX[2] = axisX.z;
						b.axisY[0] = axisY.x, b.axisY[1] = axisY.y, b.axisY[2] = axisY.z;
					}
					if (n % (c.every * 2) == 0)
						Throw({3, 7.f, .08f, .14f, 1.6f, 1.f, 1.f, .4f}, at, color);
					if (n % (c.every * 16) == 0)
						Dust(at, color, 1.f, .6f);
					n++;
				}
	}

	void Effects::Update(float dt) {
		vibration = std::max(vibration - dt, 0.f);

		fallen.clear();
		for (std::size_t i = 0; i < falling.size();) {
			if (MoveChunk(*falling[i], dt)) {
				i++;
			} else {
				Burst(*falling[i]);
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
		noises.clear();
		bricks.Update(dt, isGone ? &gone : nullptr, [this](Brick &b, Bricks::Event event) {
			const Vector3 place = MakeVector3(b.x, b.y, b.z);
			if (event == Bricks::Event::Splash) {
				Ripple(MakeVector3(b.x, b.y, 62.9f));
				return;
			}
			if ((place - lastEye).GetPoweredLength() < 16.f * 16.f && noises.size() < 2) {
				SoundParam param;
				param.referenceDistance = .6f;
				noises.push_back({place, b.noise > 1.f ? SoundId::RifleShell : SoundId::SmgShell, param});
			}
			b.noise = 0.f;
		});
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
		for (const auto &c : falling) {
			renderer.LightLike(surface, c->matrix.GetOrigin());
			renderer.Add(*c->model, c->matrix);
		}
	}

	void Effects::AddPieces(Solids &solids) const {
		solids.dots = fragments;
		solids.dotCount = numFragments;
		solids.bricks = bricks.Get();
		solids.brickCount = bricks.GetCount();
	}

	void Effects::AddSparks(Solids &solids) const {
		static std::vector<Dot> sparks;
		sparks.clear();
		for (int i = 0; i < numFragments; i++)
			if (fragments[i].glow != 0.f)
				sparks.push_back(fragments[i]);
		solids.dots = sparks.data();
		solids.dotCount = static_cast<int>(sparks.size());
	}

	void Effects::DrawTrails(ModelRenderer &renderer, bool look) {
		for (Trail &t : trails) {
			t.shown = true;
			if (look && !surface.IsVisible(lastEye, t.from + t.direction * std::min(t.position, t.length)))
				continue;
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
				s.isVisible = surface.IsVisible(lastEye, s.position);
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
			  s.glow ? MakeVector3(1.f, 1.f, 1.f)
			  : surface.IsNight() ? surface.LampsAt(s.position, true)
			                      : surface.LightAt(s.position);
			uint32_t color =
			  RGBA(static_cast<uint32_t>(std::min(s.r * light.x, 1.f) * 255.f),
			       static_cast<uint32_t>(std::min(s.g * light.y, 1.f) * 255.f),
			       static_cast<uint32_t>(std::min(s.b * light.z, 1.f) * 255.f),
			       static_cast<uint32_t>(alpha * 128.f));
			if (!s.glow)
				color = atmosphere.Fog(color, sqrtf(v.x * v.x + v.z * v.z));
			// a picture's colours count from 0 to 0x80
			color = (color & 0xff000000U) | ((color >> 1) & 0x7f7f7fU);
			const float xy[8] = {x - w, y - h, x + w, y - h, x - w, y + h, x + w, y + h};
			gfx.ImageQuad(xy, BallRect.x, BallRect.y, BallRect.w, BallRect.h, color, s.glow);
		}
	}
} // namespace ps2
