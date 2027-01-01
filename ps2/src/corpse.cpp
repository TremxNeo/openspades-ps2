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

#include "vu0.h"

using spades::IntVector3;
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
		// in the order of `Corpse::NodeType`
		constexpr NodeInfo NodeInfos[] = {{.2f, 1.f}, {.2f, 1.f},   {.2f, 1.f},
		                                  {.2f, 1.f}, {.1f, 2.f},   {.1f, 2.f},
		                                  {.1f, 1.25f}, {.1f, 1.25f}, {.3f, 1.25f}};

		constexpr float HeadMass = 1.25f, ShoulderMass = 1.f;
		/** How much of what is wrong between head and shoulders the head makes up for. */
		constexpr float HeadShare = HeadMass / (HeadMass + ShoulderMass * .5f);

		constexpr float WaterLevel = 63.f;
		/** How deep something is when all of it is in the water, and where it floats. */
		constexpr float WaterBand = 0.6f, FloatDepth = 0.15f;

		float &Along(Vector3 &v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

		/** A body rests when nothing has moved further than `StillDistance` in `StillTime`. */
		constexpr float StillTime = 0.4f, StillDistance = 0.03f;
	} // namespace

	// Two after another never share a node, which `Solve` relies on.
	const Corpse::Pair Corpse::Pairs[NumConstraints] = {
	  {Torso1, Torso2, 0.f}, {Torso3, Torso4, 0.f}, {Torso1, Torso4, 0.f}, {Torso2, Torso3, 0.f},
	  {Torso1, Torso3, 0.f}, {Torso2, Torso4, 0.f}, {Arm1, Torso1, 0.f},   {Arm2, Torso2, 0.f},
	  {Leg1, Torso3, 0.f},   {Leg2, Torso4, 0.f},
	  // arms cannot fold into the chest, or legs into the belly
	  {Arm1, Torso3, 1.f},   {Arm2, Torso4, 1.f},   {Leg1, Torso2, 1.95f}, {Leg2, Torso1, 1.95f}};

	Corpse::Corpse(Player &p) : playerId(p.GetId()), color(MakeVector3(p.GetColor()) / 255.f) {
		headSpin = headSpinSpeed = MakeVector3(0, 0, 0);
		origin = p.GetOrigin().Floor();

		const Vector3 front = p.GetFront();
		const float yaw = atan2f(front.y, front.x) + Pi * .5f;
		const float pitch = -atan2f(front.z, sqrtf(front.x * front.x + front.y * front.y));
		const float armPitch = pitch < 0.f ? pitch * .9f : pitch;

		Matrix4 lower = Matrix4::Translate(p.GetOrigin() - MakeVector3(origin)) *
		                Matrix4::Rotate(MakeVector3(0, 0, 1), yaw);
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
		for (int i = 0; i < NumConstraints; i++) {
			const Pair &pair = Pairs[i];
			const float massA = NodeInfos[pair.a].inverseMass, massB = NodeInfos[pair.b].inverseMass;
			const float distance = (nodes[pair.b].position - nodes[pair.a].position).GetLength();
			const bool isLimit = pair.least > 0.f;
			const float share = (isLimit ? LimitStiffness : 1.f) / (massA + massB);
			constraints[i] = {isLimit ? std::min(pair.least, distance) : distance, share * massA,
			                  share * massB, isLimit ? 0.f : 1.f};
		}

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

	void Corpse::BendNeck() {
		Vector3 &head = nodes[Head].position, &s1 = nodes[Torso1].position,
		        &s2 = nodes[Torso2].position;
		const Vector3 middle = (s1 + s2) * .5f;
		Vector3 up = middle - (nodes[Torso3].position + nodes[Torso4].position) * .5f;
		const float upLength = up.GetLength();
		Vector3 way = head - middle;
		const float length = way.GetLength();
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

	/** For the head, which is always as far from the middle of the shoulders. */
	static constexpr float Neck[8] __attribute__((aligned(16))) = {
	  NeckLength, HeadShare, 1.f - HeadShare, .5f, NeckMinDot * NeckMinDot, 0.f, 0.f, 0.f};

	void Corpse::Solve() {
#if PS2_VU0
		// The nodes are in vf1 to vf9 all the time.
		asm volatile("lqc2     $vf1, 0x00(%0)\n"
		             "lqc2     $vf2, 0x20(%0)\n"
		             "lqc2     $vf3, 0x40(%0)\n"
		             "lqc2     $vf4, 0x60(%0)\n"
		             "lqc2     $vf5, 0x80(%0)\n"
		             "lqc2     $vf6, 0xa0(%0)\n"
		             "lqc2     $vf7, 0xc0(%0)\n"
		             "lqc2     $vf8, 0xe0(%0)\n"
		             "lqc2     $vf9, 0x100(%0)\n"
		             "lqc2     $vf22, 0x00(%1)\n"
		             "lqc2     $vf23, 0x10(%1)\n"
		             :
		             : "r"(nodes), "r"(Neck)
		             : "memory");
// Two constraints, between node A and node B, and between node C and node D.
#define PS2_SOLVE_TWO(at0, at1, A, B, C, D)                                                       \
	"lqc2     $vf20, " at0 "(%0)\n"                                                               \
	"lqc2     $vf21, " at1 "(%0)\n"                                                               \
	"vsub.xyz $vf10, " B ", " A "\n"                                                              \
	"vsub.xyz $vf11, " D ", " C "\n"                                                              \
	"vmul.xyz $vf12, $vf10, $vf10\n"                                                              \
	"vmul.xyz $vf13, $vf11, $vf11\n"                                                              \
	"vaddy.x  $vf12, $vf12, $vf12y\n"                                                             \
	"vaddy.x  $vf13, $vf13, $vf13y\n"                                                             \
	"vaddz.x  $vf12, $vf12, $vf12z\n"                                                             \
	"vaddz.x  $vf13, $vf13, $vf13z\n"                                                             \
	"vrsqrt   $Q, $vf0w, $vf12x\n"                                                                \
	"vwaitq\n"                                                                                    \
	"vmulq.x  $vf14, $vf20, $Q\n"                                                                 \
	"vrsqrt   $Q, $vf0w, $vf13x\n"                                                                \
	"vsubx.w  $vf14, $vf0, $vf14x\n" /* 1 - rest / length */                                      \
	"vminiw.w $vf14, $vf14, $vf20w\n"                                                             \
	"vmulw.yz $vf14, $vf20, $vf14w\n"                                                             \
	"vmulaw.xyz $ACC, " A ", $vf0w\n"                                                             \
	"vmaddy.xyz " A ", $vf10, $vf14y\n"                                                           \
	"vmulaw.xyz $ACC, " B ", $vf0w\n"                                                             \
	"vmsubz.xyz " B ", $vf10, $vf14z\n"                                                           \
	"vwaitq\n"                                                                                    \
	"vmulq.x  $vf15, $vf21, $Q\n"                                                                 \
	"vsubx.w  $vf15, $vf0, $vf15x\n"                                                              \
	"vminiw.w $vf15, $vf15, $vf21w\n"                                                             \
	"vmulw.yz $vf15, $vf21, $vf15w\n"                                                             \
	"vmulaw.xyz $ACC, " C ", $vf0w\n"                                                             \
	"vmaddy.xyz " C ", $vf11, $vf15y\n"                                                           \
	"vmulaw.xyz $ACC, " D ", $vf0w\n"                                                             \
	"vmsubz.xyz " D ", $vf11, $vf15z\n"
		for (int i = 0; i < Iterations; i++) {
			int bend;
			asm volatile(
			  PS2_SOLVE_TWO("0x00", "0x10", "$vf1", "$vf2", "$vf3", "$vf4")
			  PS2_SOLVE_TWO("0x20", "0x30", "$vf1", "$vf4", "$vf2", "$vf3")
			  PS2_SOLVE_TWO("0x40", "0x50", "$vf1", "$vf3", "$vf2", "$vf4")
			  PS2_SOLVE_TWO("0x60", "0x70", "$vf5", "$vf1", "$vf6", "$vf2")
			  PS2_SOLVE_TWO("0x80", "0x90", "$vf7", "$vf3", "$vf8", "$vf4")
			  PS2_SOLVE_TWO("0xa0", "0xb0", "$vf5", "$vf3", "$vf6", "$vf4")
			  PS2_SOLVE_TWO("0xc0", "0xd0", "$vf7", "$vf2", "$vf8", "$vf1")
			  :
			  : "r"(constraints)
			  : "memory");
			// the neck
			asm volatile("vadd.xyz  $vf10, $vf1, $vf2\n"
			             "vmulw.xyz $vf10, $vf10, $vf22w\n"
			             "vsub.xyz  $vf11, $vf9, $vf10\n" // from the middle to the head
			             "vmul.xyz  $vf12, $vf11, $vf11\n"
			             "vaddy.x   $vf12, $vf12, $vf12y\n"
			             "vaddz.x   $vf12, $vf12, $vf12z\n"
			             "vrsqrt    $Q, $vf0w, $vf12x\n"
			             "vwaitq\n"
			             "vmulq.x   $vf14, $vf22, $Q\n"
			             "vsubx.w   $vf14, $vf0, $vf14x\n"
			             "vmulw.yz  $vf14, $vf22, $vf14w\n"
			             "vmulaw.xyz $ACC, $vf9, $vf0w\n"
			             "vmsuby.xyz $vf9, $vf11, $vf14y\n"
			             "vmulaw.xyz $ACC, $vf1, $vf0w\n"
			             "vmaddz.xyz $vf1, $vf11, $vf14z\n"
			             "vmulaw.xyz $ACC, $vf2, $vf0w\n"
			             "vmaddz.xyz $vf2, $vf11, $vf14z\n"
			             // twice as long as they are: from the hips to the shoulders, and to the head
			             "vadd.xyz  $vf15, $vf3, $vf4\n"
			             "vadd.xyz  $vf10, $vf1, $vf2\n"
			             "vadd.xyz  $vf11, $vf9, $vf9\n"
			             "vsub.xyz  $vf12, $vf10, $vf15\n"
			             "vsub.xyz  $vf13, $vf11, $vf10\n"
			             "vmul.xyz  $vf15, $vf12, $vf12\n"
			             "vmul.xyz  $vf16, $vf13, $vf13\n"
			             "vmul.xyz  $vf17, $vf12, $vf13\n"
			             "vaddy.x   $vf15, $vf15, $vf15y\n"
			             "vaddy.x   $vf16, $vf16, $vf16y\n"
			             "vaddy.x   $vf17, $vf17, $vf17y\n"
			             "vaddz.x   $vf15, $vf15, $vf15z\n"
			             "vaddz.x   $vf16, $vf16, $vf16z\n"
			             "vaddz.x   $vf17, $vf17, $vf17z\n"
			             "vmulx.x   $vf15, $vf15, $vf23x\n"
			             "vabs.x    $vf18, $vf17\n"
			             "vmula.x   $ACC, $vf17, $vf18\n"
			             "vmsub.x   $vf17, $vf15, $vf16\n"
			             "qmfc2     %0, $vf17\n"
			             "sra       %0, %0, 31\n"
			             : "=r"(bend));
			if (!bend)
				continue;
			asm volatile("sqc2     $vf1, 0x00(%0)\n"
			             "sqc2     $vf2, 0x20(%0)\n"
			             "sqc2     $vf3, 0x40(%0)\n"
			             "sqc2     $vf4, 0x60(%0)\n"
			             "sqc2     $vf9, 0x100(%0)\n"
			             :
			             : "r"(nodes)
			             : "memory");
			BendNeck();
			asm volatile("lqc2     $vf1, 0x00(%0)\n"
			             "lqc2     $vf2, 0x20(%0)\n"
			             "lqc2     $vf9, 0x100(%0)\n"
			             :
			             : "r"(nodes)
			             : "memory");
		}
#undef PS2_SOLVE_TWO
		asm volatile("sqc2     $vf1, 0x00(%0)\n"
		             "sqc2     $vf2, 0x20(%0)\n"
		             "sqc2     $vf3, 0x40(%0)\n"
		             "sqc2     $vf4, 0x60(%0)\n"
		             "sqc2     $vf5, 0x80(%0)\n"
		             "sqc2     $vf6, 0xa0(%0)\n"
		             "sqc2     $vf7, 0xc0(%0)\n"
		             "sqc2     $vf8, 0xe0(%0)\n"
		             "sqc2     $vf9, 0x100(%0)\n"
		             :
		             : "r"(nodes)
		             : "memory");
#else
		for (int i = 0; i < Iterations; i++) {
			for (int k = 0; k < NumConstraints; k++) {
				const Constraint &c = constraints[k];
				Vector3 &a = nodes[Pairs[k].a].position, &b = nodes[Pairs[k].b].position;
				const Vector3 way = b - a;
				const float square = way.GetPoweredLength();
				if (square == 0.f)
					continue;
				const float part = std::min(1.f - c.rest / sqrtf(square), c.most);
				a += way * (part * c.shareA);
				b -= way * (part * c.shareB);
			}
			Vector3 &head = nodes[Head].position, &s1 = nodes[Torso1].position,
			        &s2 = nodes[Torso2].position;
			const Vector3 way = head - (s1 + s2) * Neck[3];
			const float square = way.GetPoweredLength();
			if (square == 0.f)
				continue;
			const float part = 1.f - Neck[0] / sqrtf(square);
			head -= way * (part * Neck[1]);
			s1 += way * (part * Neck[2]);
			s2 += way * (part * Neck[2]);
			BendNeck();
		}
#endif
	}

	void Corpse::Collide(Node &n, float radius, const GameMap &map) const {
		// The block that `p` is in, which is never solid. Most of what is looked at is in the
		// same one.
		int cell[3] = {static_cast<int>(floorf(n.last.x)), static_cast<int>(floorf(n.last.y)),
		               static_cast<int>(floorf(n.last.z))};
		const auto isInBlock = [&](int x, int y, int z) {
			return map.ClipBox(origin.x + x, origin.y + y, origin.z + z);
		};
		// one that starts in a block may leave it
		if (isInBlock(cell[0], cell[1], cell[2]))
			return;
		const auto isSolid = [&](int axis, int place) {
			if (place == cell[axis])
				return false;
			return isInBlock(axis == 0 ? place : cell[0], axis == 1 ? place : cell[1],
			                 axis == 2 ? place : cell[2]);
		};

		Vector3 way = n.position - n.last, p = n.last;
		bool blocked[3] = {false, false, false};
		// one axis at a time, so it slides along walls and the ground
		for (int axis = 0; axis < 3; axis++) {
			const float step = Along(way, axis);
			if (step == 0.f)
				continue;
			const bool forward = step > 0.f;
			const float reach = forward ? radius : -radius;
			const float from = Along(p, axis), edge = floorf(from + (step + reach));
			if (!isSolid(axis, static_cast<int>(edge))) {
				Along(p, axis) = from + step;
				cell[axis] = static_cast<int>(floorf(from + step));
				continue;
			}
			// up to the block, not just to where it was
			const float target =
			  forward ? edge - radius - ContactSkin : edge + 1.f + radius + ContactSkin;
			if ((forward ? target > from : target < from) &&
			    !isSolid(axis, static_cast<int>(floorf(target + reach)))) {
				Along(p, axis) = target;
				cell[axis] = static_cast<int>(floorf(target));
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

	void Corpse::Step(const GameMap &map, const WaterWaves &waves) {
		const Vector3 corner = MakeVector3(origin);
		const float waterLevel = WaterLevel - corner.z;
		for (Node &n : nodes) {
			Vector3 way = n.position - n.last;
			n.last = n.position;
			if (n.position.z <= waterLevel - WaterWaves::Highest) {
				way *= 1.f - AirDrag * StepTime;
				way.z += Gravity * StepTime * StepTime;
			} else {
				// each rides its own part of the waves
				const float surface =
				  waterLevel - waves.GetHeight(corner.x + n.position.x, corner.y + n.position.y);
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
			const Vector3 p = MakeVector3(origin) + nodes[i].position;
			if (map.ClipBox(p.x, p.y, p.z + NodeInfos[i].radius + .1f))
				found |= 1U << i;
		}
		return found;
	}

	void Corpse::FollowWithOrigin() {
		constexpr float Close = 4.f;
		const Vector3 &p = nodes[Torso1].position;
		if (fabsf(p.x) < Close && fabsf(p.y) < Close && fabsf(p.z) < Close)
			return;
		const IntVector3 blocks = p.Floor();
		const Vector3 way = MakeVector3(blocks);
		origin += blocks;
		for (int i = 0; i < NumNodes; i++) {
			nodes[i].position -= way;
			nodes[i].last -= way;
			still[i] -= way;
		}
	}

	void Corpse::Update(float dt, const GameMap &map, const WaterWaves &waves) {
		if (resting) {
			if (!(support & ~FindSupport(map)))
				return;
			resting = false;
			stillTime = 0.f;
		}

		pending = std::min(pending + dt, MaxFrameTime);
		for (; pending >= StepTime; pending -= StepTime)
			Step(map, waves);
		FollowWithOrigin();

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
		return MakeVector3(origin) + sum * (1.f / NumNodes);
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
		const Vector3 place = MakeVector3(origin) + middle;
		pose.torso = Matrix4::FromAxis(right, -front, -down, place);

		// the head looks where the torso does, along the neck
		const Vector3 neck = (at(Head) - middle).Normalize();
		Vector3 face = front - neck * Vector3::Dot(front, neck);
		if (face.GetPoweredLength() < MinLength)
			face = Vector3::Cross(-shoulders, neck);
		face = face.Normalize();
		pose.head = Matrix4::FromAxis(-Vector3::Cross(face, neck).Normalize(), face, -neck, place);
		const float angle = headSpin.GetLength();
		if (angle > MinSpinAngle)
			pose.head = Matrix4::Translate(place) * Matrix4::Rotate(headSpin, angle) *
			            Matrix4::Translate(-place) * pose.head;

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

	bool Corpse::IsInWay(Vector3 from, Vector3 way) const {
		/** More than any part of it is from its middle, and about how thick it is. */
		constexpr float Reach = 2.5f, Thick = 0.25f;
		if (PoweredDistanceToLine(GetCenter(), from, way) > Reach * Reach)
			return false;
		const Vector3 start = from - MakeVector3(origin);
		const auto at = [&](NodeType n) { return nodes[n].position; };
		const Vector3 shoulders = (at(Torso1) + at(Torso2)) * .5f,
		              hips = (at(Torso3) + at(Torso4)) * .5f;
		const Vector3 bones[][2] = {
		  {at(Torso1), at(Torso4)}, {at(Torso2), at(Torso3)}, {shoulders, hips},
		  {at(Torso1), at(Arm1)},   {at(Torso2), at(Arm2)},   {at(Torso3), at(Leg1)},
		  {at(Torso4), at(Leg2)},   {shoulders, at(Head)}};
		// along each bone, in steps that are shorter than it is thick
		for (const auto &bone : bones)
			for (int i = 0; i <= 4; i++)
				if (PoweredDistanceToLine(bone[0] + (bone[1] - bone[0]) * (i * .25f), start, way) <
				    Thick * Thick)
					return true;
		return false;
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

	void Corpses::Update(float dt, const GameMap &map, const WaterWaves &waves, Vector3 eye) {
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
			c->Update(dt, map, waves);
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
