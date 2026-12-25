/*
 Copyright (c) 2013 yvt

 This file is part of OpenSpades.

 OpenSpades is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 OpenSpades is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with OpenSpades.  If not, see <http://www.gnu.org/licenses/>.

 */
//
// `Sources/Client/Corpse.cpp` of ZeroSpades (https://github.com/siecvi/zerospades), for the
// PS2. New here: bodies come to rest, and explosions move them. The arms and legs are
// placed as in OpenSpades, because the port has its models.

#include "corpse.h"

#include <algorithm>
#include <cmath>

using spades::MakeVector3;
using spades::Matrix4;
using spades::Mix;
using spades::SampleRandomFloat;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Player;

namespace ps2 {
	namespace {
		constexpr float Pi = static_cast<float>(M_PI);

		// It moves in steps that are always the same, so it falls the same way at any frame
		// rate, and the bones stay stiff.
		constexpr float StepTime = 1.f / 240.f;
		/** Longer frames make it slower. */
		constexpr float MaxFrameTime = 0.05f;
		/** How often the bones get their length back in each step. */
		constexpr int Iterations = 4;
		/** In blocks per step, so that nothing skips a block. */
		constexpr float MaxStepDistance = 0.4f;

		/** Shorter vectors have no direction. */
		constexpr float MinLength = 1.e-4f;
		constexpr float MinSpinAngle = 1.e-3f;

		constexpr float Gravity = 32.f;
		constexpr float AirDrag = 0.5f;

		constexpr float Restitution = 0.2f;
		/** Slower than this, nothing bounces, in blocks per second. */
		constexpr float MinBounceSpeed = 1.5f;
		constexpr float ContactSkin = 0.001f;
		/** What is left of the speed along a block after one step: exp(-10 * StepTime). */
		constexpr float ContactFriction = 0.95919f;
		constexpr float RestSpeed = 0.2f;

		constexpr float LimitStiffness = 0.5f;
		/** From the middle of the shoulders to the head. */
		constexpr float NeckLength = 0.6f;
		/** The head can lean about 45 degrees to the side. */
		constexpr float NeckMinDot = 0.7f;
		constexpr float NeckStiffness = 0.3f;

		constexpr float HeadSpinStiffness = 120.f, HeadSpinDamping = 6.f;
		constexpr float HeadSpinGain = 0.9f, HeadSpinMax = 1.3f, SpinRestSpeed = 0.02f;
		/** How much of what hits the head the shoulders get. */
		constexpr float ShoulderShare = 0.2f;

		struct NodeInfo {
			float radius, inverseMass;
		};
		/** In the order of `Corpse::NodeType`. */
		constexpr NodeInfo NodeInfos[] = {{.2f, 1.f}, {.2f, 1.f},   {.2f, 1.f},
		                                  {.2f, 1.f}, {.1f, 2.f},   {.1f, 2.f},
		                                  {.1f, 1.25f}, {.1f, 1.25f}, {.3f, 1.25f}};

		constexpr float WaterLevel = 63.f, WaveHeight = 0.15f;
		/** How deep something is when all of it is in the water, and where it floats. */
		constexpr float WaterBand = 0.6f, FloatDepth = 0.15f;

		float GetWaterHeight(float x, float y, float time) {
			const float sum = sinf(time * 4.f + (x * .8f + y * .6f) * 1.5f) +
			                  sinf(time * 6.8f + (x * -.4f + y * .9f) * 1.5f) * .5f;
			return WaterLevel + WaveHeight / 1.5f * sum;
		}

		float &Along(Vector3 &v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

		/** A body rests when nothing has moved further than `StillDistance` in `StillTime`. */
		constexpr float StillTime = 0.4f, StillDistance = 0.03f;
	} // namespace

	Corpse::Corpse(Player &p) : playerId(p.GetId()), color(MakeVector3(p.GetColor()) / 255.f) {
		headSpin = headSpinSpeed = MakeVector3(0, 0, 0);

		const Vector3 front = p.GetFront();
		const float yaw = atan2f(front.y, front.x) + Pi * .5f;
		const float pitch = -atan2f(front.z, sqrtf(front.x * front.x + front.y * front.y));
		const float armPitch = pitch < 0.f ? pitch * .9f : pitch;

		Matrix4 lower =
		  Matrix4::Translate(p.GetOrigin()) * Matrix4::Rotate(MakeVector3(0, 0, 1), yaw);
		Matrix4 torso;
		if (p.GetInput().crouch) {
			lower = lower * Matrix4::Translate(0, 0, -.4f);
			torso = lower * Matrix4::Translate(0, 0, -.3f);
			Set(Torso1, torso, .4f, -.15f, .1f);
			Set(Torso2, torso, -.4f, -.15f, .1f);
			Set(Torso3, torso, -.4f, .8f, .7f);
			Set(Torso4, torso, .4f, .8f, .7f);
		} else {
			torso = lower * Matrix4::Translate(0, 0, -1.1f);
			Set(Torso1, torso, .4f, 0, .1f);
			Set(Torso2, torso, -.4f, 0, .1f);
			Set(Torso3, torso, -.4f, 0, 1);
			Set(Torso4, torso, .4f, 0, 1);
		}
		const Matrix4 head = torso * Matrix4::Rotate(MakeVector3(1, 0, 0), pitch),
		              arms = torso * Matrix4::Rotate(MakeVector3(1, 0, 0), armPitch);
		Set(Leg1, lower, -.4f, 0, 1);
		Set(Leg2, lower, .4f, 0, 1);
		Set(Arm1, arms, .4f, -.8f, .1f);
		Set(Arm2, arms, .1f, -.8f, .1f);
		Set(Head, head, 0, 0, -.9f);

		// The bones have the length that they have in this pose, so nothing jumps.
		AddBone(Torso1, Torso2);
		AddBone(Torso3, Torso4);
		AddBone(Torso1, Torso4);
		AddBone(Torso2, Torso3);
		AddBone(Torso1, Torso3);
		AddBone(Torso2, Torso4);
		AddBone(Arm1, Torso1);
		AddBone(Arm2, Torso2);
		AddBone(Leg1, Torso3);
		AddBone(Leg2, Torso4);
		// arms cannot fold into the chest, or legs into the belly
		AddLimit(Arm1, Torso3, 1.f);
		AddLimit(Arm2, Torso4, 1.f);
		AddLimit(Leg1, Torso2, 1.95f);
		AddLimit(Leg2, Torso1, 1.95f);

		// The neck in particular may not be right yet, and that must not become speed.
		for (int i = 0; i < 16; i++)
			Solve();
		for (int i = 0; i < NumNodes; i++) {
			nodes[i].last = still[i] = nodes[i].position;
			// no two of them fall the same way
			AddVelocity(i, MakeVector3(SampleRandomFloat() - SampleRandomFloat(),
			                           SampleRandomFloat() - SampleRandomFloat(), 0.f) * 2.f);
		}
	}

	void Corpse::Set(NodeType n, const Matrix4 &matrix, float x, float y, float z) {
		nodes[n].position = nodes[n].last = (matrix * MakeVector3(x, y, z)).GetXYZ();
	}

	void Corpse::AddBone(NodeType a, NodeType b) {
		Constraint &c = constraints[numConstraints++];
		c.a = a;
		c.b = b;
		c.isLimit = false;
		c.rest = (nodes[b].position - nodes[a].position).GetLength();
		c.share = 1.f / (NodeInfos[a].inverseMass + NodeInfos[b].inverseMass);
	}

	void Corpse::AddLimit(NodeType a, NodeType b, float least) {
		AddBone(a, b);
		Constraint &c = constraints[numConstraints - 1];
		c.isLimit = true;
		// no more than the pose has
		c.rest = std::min(least, c.rest);
		c.share *= LimitStiffness;
	}

	void Corpse::AddVelocity(int node, Vector3 velocity) {
		nodes[node].last -= velocity * StepTime;
	}

	void Corpse::AddImpulse(Vector3 velocity) {
		for (int i = 0; i < NumNodes; i++)
			AddVelocity(i, velocity);
		resting = false;
		stillTime = 0.f;
	}

	void Corpse::AddHeadImpulse(Vector3 velocity, float spin) {
		AddVelocity(Head, velocity);
		AddVelocity(Torso1, velocity * ShoulderShare);
		AddVelocity(Torso2, velocity * ShoulderShare);
		// the head tilts the way the hit pushes it
		const float gain = HeadSpinGain * spin;
		headSpinSpeed += Vector3::Cross(MakeVector3(0, 0, -1), velocity) * gain;
		headSpinSpeed.z +=
		  (SampleRandomFloat() - SampleRandomFloat()) * velocity.GetLength() * gain;
	}

	void Corpse::SolveNeck() {
		Vector3 &head = nodes[Head].position, &s1 = nodes[Torso1].position,
		        &s2 = nodes[Torso2].position;
		constexpr float HeadMass = NodeInfos[Head].inverseMass,
		                ShoulderMass = NodeInfos[Torso1].inverseMass;
		constexpr float HeadShare = HeadMass / (HeadMass + ShoulderMass * .5f);

		// the head is always as far from the middle of the shoulders
		Vector3 middle = (s1 + s2) * .5f, way = head - middle;
		float length = way.GetLength();
		if (length < MinLength)
			return;
		const Vector3 shift =
		  way * ((length - NeckLength) / (length * (HeadMass + ShoulderMass * .5f)));
		head -= shift * HeadMass;
		s1 += shift * (ShoulderMass * .5f);
		s2 += shift * (ShoulderMass * .5f);

		// and the neck only bends so far away from where the torso points
		middle = (s1 + s2) * .5f;
		Vector3 up = middle - (nodes[Torso3].position + nodes[Torso4].position) * .5f;
		const float upLength = up.GetLength();
		way = head - middle;
		length = way.GetLength();
		if (upLength < MinLength || length < MinLength)
			return;
		up *= 1.f / upLength;
		way *= 1.f / length;
		const float dot = Vector3::Dot(way, up);
		if (dot >= NeckMinDot)
			return;
		Vector3 aside = way - up * dot;
		float asideLength = aside.GetLength();
		if (asideLength < MinLength) {
			// right below the neck, so any direction will do
			aside = Vector3::Cross(up, s1 - s2);
			asideLength = aside.GetLength();
			if (asideLength < MinLength)
				return;
		}
		constexpr float NeckSine = 0.714143f; // sqrt(1 - NeckMinDot^2)
		const Vector3 target = up * NeckMinDot + aside * (NeckSine / asideLength);
		const Vector3 correction = (middle + target * length - head) * NeckStiffness;
		// The shoulders get their part, or a head in a corner would push the others away.
		head += correction * HeadShare;
		s1 -= correction * (1.f - HeadShare);
		s2 -= correction * (1.f - HeadShare);
	}

	void Corpse::Solve() {
		for (int i = 0; i < Iterations; i++) {
			for (int k = 0; k < numConstraints; k++) {
				const Constraint &c = constraints[k];
				Vector3 &a = nodes[c.a].position, &b = nodes[c.b].position;
				const Vector3 way = b - a;
				const float square = way.GetPoweredLength();
				if ((c.isLimit && square >= c.rest * c.rest) || square < MinLength * MinLength)
					continue;
				const Vector3 correction = way * ((1.f - c.rest / sqrtf(square)) * c.share);
				a += correction * NodeInfos[c.a].inverseMass;
				b -= correction * NodeInfos[c.b].inverseMass;
			}
			SolveNeck();
		}
	}

	void Corpse::Collide(Node &n, float radius, const GameMap &map) {
		// one that starts in a block may leave it
		if (map.ClipBox(n.last.x, n.last.y, n.last.z))
			return;

		Vector3 way = n.position - n.last, p = n.last;
		bool blocked[3] = {false, false, false};
		// one axis at a time, so it slides along walls and the ground
		for (int axis = 0; axis < 3; axis++) {
			const float step = Along(way, axis);
			if (step == 0.f)
				continue;
			const bool forward = step > 0.f;
			const float reach = forward ? radius : -radius;
			Vector3 probe = p;
			Along(probe, axis) += step + reach;
			if (!map.ClipBox(probe.x, probe.y, probe.z)) {
				Along(p, axis) += step;
				continue;
			}
			// up to the block, not just to where it was
			const float edge = floorf(Along(probe, axis));
			const float target =
			  forward ? edge - radius - ContactSkin : edge + 1.f + radius + ContactSkin;
			if (forward ? target > Along(p, axis) : target < Along(p, axis)) {
				Vector3 check = p;
				Along(check, axis) = target + reach;
				if (!map.ClipBox(check.x, check.y, check.z))
					Along(p, axis) = target;
			}
			Along(way, axis) = fabsf(step) < MinBounceSpeed * StepTime ? 0.f : -step * Restitution;
			blocked[axis] = true;
		}
		if (blocked[0] || blocked[1] || blocked[2]) {
			for (int axis = 0; axis < 3; axis++)
				if (!blocked[axis])
					Along(way, axis) *= ContactFriction;
			constexpr float RestDistance = RestSpeed * StepTime;
			if (way.GetPoweredLength() < RestDistance * RestDistance)
				way = MakeVector3(0, 0, 0);
		}
		n.position = p;
		n.last = p - way;
	}

	void Corpse::Step(const GameMap &map, float worldTime) {
		for (Node &n : nodes) {
			Vector3 way = n.position - n.last;
			n.last = n.position;
			if (n.position.z <= WaterLevel - WaveHeight) {
				way *= 1.f - AirDrag * StepTime;
				way.z += Gravity * StepTime * StepTime;
			} else {
				// each rides its own part of the waves
				const float surface = GetWaterHeight(n.position.x, n.position.y, worldTime);
				const float under = std::max(0.f, std::min((n.position.z - surface) / WaterBand, 1.f));
				const float drag = 1.f - Mix(AirDrag, 4.f, under) * StepTime;
				way.x *= drag;
				way.y *= drag;
				way.z *= 1.f - Mix(AirDrag, 25.f, under) * StepTime;
				way.z += Gravity * (1.f - WaterBand / FloatDepth * under) * StepTime * StepTime;
			}
			const float square = way.GetPoweredLength();
			if (square > MaxStepDistance * MaxStepDistance)
				way *= MaxStepDistance / sqrtf(square);
			n.position += way;
		}
		Solve();
		for (int i = 0; i < NumNodes; i++)
			Collide(nodes[i], NodeInfos[i].radius, map);

		// a spring turns the head back
		if (headSpin.GetPoweredLength() < MinSpinAngle * MinSpinAngle &&
		    headSpinSpeed.GetPoweredLength() < SpinRestSpeed * SpinRestSpeed) {
			headSpin = headSpinSpeed = MakeVector3(0, 0, 0);
			return;
		}
		headSpinSpeed +=
		  (headSpin * -HeadSpinStiffness - headSpinSpeed * HeadSpinDamping) * StepTime;
		headSpin += headSpinSpeed * StepTime;
		const float angle = headSpin.GetLength();
		if (angle > HeadSpinMax) {
			const Vector3 outward = headSpin * (1.f / angle);
			headSpin = outward * HeadSpinMax;
			headSpinSpeed -= outward * std::max(Vector3::Dot(headSpinSpeed, outward), 0.f);
		}
	}

	uint32_t Corpse::FindSupport(const GameMap &map) const {
		uint32_t found = 0;
		for (int i = 0; i < NumNodes; i++) {
			const Vector3 &p = nodes[i].position;
			if (map.ClipBox(p.x, p.y, p.z + NodeInfos[i].radius + .1f))
				found |= 1U << i;
		}
		return found;
	}

	void Corpse::Update(float dt, const GameMap &map, float worldTime) {
		if (resting) {
			if (!(support & ~FindSupport(map)))
				return;
			resting = false;
			stillTime = 0.f;
		}

		pending = std::min(pending + dt, MaxFrameTime);
		for (; pending >= StepTime; pending -= StepTime)
			Step(map, worldTime - pending);

		stillTime += dt;
		if (stillTime < StillTime)
			return;
		stillTime = 0.f;
		bool moves = headSpin.x != 0.f || headSpin.y != 0.f || headSpin.z != 0.f;
		for (int i = 0; i < NumNodes; i++) {
			const Vector3 p = nodes[i].position;
			moves = moves || (p - still[i]).GetPoweredLength() > StillDistance * StillDistance;
			still[i] = p;
		}
		if (moves)
			return;
		support = FindSupport(map);
		resting = support != 0;
		for (Node &n : nodes)
			n.last = n.position;
	}

	Vector3 Corpse::GetCenter() const {
		Vector3 sum = MakeVector3(0, 0, 0);
		for (const Node &n : nodes)
			sum += n.position;
		return sum * (1.f / NumNodes);
	}

	Corpse::Pose Corpse::GetPose() const {
		const auto at = [&](NodeType n) { return nodes[n].position; };
		Pose pose;

		const Vector3 shoulders = at(Torso1) - at(Torso2);
		const Vector3 middle = (at(Torso1) + at(Torso2)) * .5f;
		const Vector3 right = (shoulders + at(Torso4) - at(Torso3)).Normalize();
		Vector3 down = (at(Torso4) + at(Torso3) - at(Torso1) - at(Torso2)).Normalize();
		const Vector3 front = Vector3::Cross(right, down).Normalize();
		down = Vector3::Cross(right, front).Normalize();
		pose.torso = Matrix4::FromAxis(right, -front, -down, middle);

		// the head looks where the torso does, along the neck
		const Vector3 neck = (at(Head) - middle).Normalize();
		Vector3 face = front - neck * Vector3::Dot(front, neck);
		if (face.GetPoweredLength() < MinLength)
			face = Vector3::Cross(-shoulders, neck);
		face = face.Normalize();
		pose.head = Matrix4::FromAxis(-Vector3::Cross(face, neck).Normalize(), face, -neck, middle);
		const float angle = headSpin.GetLength();
		if (angle > MinSpinAngle)
			pose.head = Matrix4::Translate(middle) * Matrix4::Rotate(headSpin, angle) *
			            Matrix4::Translate(-middle) * pose.head;

		const auto limb = [&](NodeType end, NodeType start, float x, float z, Vector3 across) {
			const Vector3 along = (at(end) - at(start)).Normalize();
			const Vector3 y = Vector3::Cross(across, along).Normalize();
			return Matrix4::FromAxis(Vector3::Cross(y, along).Normalize(), y, along,
			                         (pose.torso * MakeVector3(x, 0.f, z)).GetXYZ());
		};
		pose.arms[0] = limb(Arm1, Torso1, .4f, .2f, -shoulders);
		pose.arms[1] = limb(Arm2, Torso2, -.4f, .2f, shoulders);
		pose.legs[0] = limb(Leg1, Torso3, .25f, .9f, shoulders);
		pose.legs[1] = limb(Leg2, Torso4, -.25f, .9f, shoulders);
		return pose;
	}

	Corpse &Corpses::Add(Player &player) {
		corpses.emplace_back(new Corpse(player));
		return *corpses.back();
	}

	const Corpse *Corpses::Find(int playerId) const {
		for (std::size_t i = corpses.size(); i > 0; i--)
			if (corpses[i - 1]->GetPlayerId() == playerId)
				return corpses[i - 1].get();
		return nullptr;
	}

	void Corpses::Remove(int playerId) {
		corpses.erase(std::remove_if(corpses.begin(), corpses.end(),
		                             [&](const std::unique_ptr<Corpse> &c) {
			                             return c->GetPlayerId() == playerId;
		                             }),
		              corpses.end());
	}

	void Corpses::Update(float dt, const GameMap &map, float worldTime, Vector3 eye) {
		if (corpses.size() > TooMany) {
			corpses.erase(corpses.begin());
		} else if (corpses.size() > Many) {
			for (std::size_t i = 0; i < corpses.size(); i++) {
				const Vector3 way = corpses[i]->GetCenter() - eye;
				const float distance = way.GetLength();
				const auto wall = map.CastRay2(
				  eye, way, static_cast<int>(fabsf(way.x) + fabsf(way.y) + fabsf(way.z)) + 1);
				if (distance > 128.f || (wall.hit && (wall.hitPos - eye).GetLength() < distance - 2.f)) {
					corpses.erase(corpses.begin() + i);
					break;
				}
			}
		}
		for (const auto &c : corpses)
			c->Update(dt, map, worldTime);
	}

	void Corpses::Blast(Vector3 origin) {
		constexpr float Reach = 9.f;
		for (const auto &c : corpses) {
			const Vector3 way = c->GetCenter() - origin;
			const float distance = way.GetLength();
			if (distance > Reach)
				continue;
			const float speed = 14.f * (1.f - distance / Reach);
			c->AddImpulse(way * (speed / std::max(distance, .5f)) + MakeVector3(0, 0, speed * -.6f));
		}
	}
} // namespace ps2
