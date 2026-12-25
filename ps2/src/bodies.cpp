// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// After `ClientPlayer::AddToSceneThirdPersonView` and the `ThirdPerson.as` skins in
// `Resources/Scripts/Skin`.

#include "bodies.h"

#include <algorithm>
#include <cmath>

#include <Client/CTFGameMode.h>
#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/IGameMode.h>
#include <Client/Player.h>
#include <Client/TCGameMode.h>
#include <Client/Weapon.h>

using spades::IntVector3;
using spades::MakeVector3;
using spades::Matrix4;
using spades::Vector3;
using spades::client::CTFGameMode;
using spades::client::IGameMode;
using spades::client::Player;
using spades::client::PlayerInput;
using spades::client::TCGameMode;
using spades::client::World;

namespace ps2 {
	namespace {
		constexpr float Pi = static_cast<float>(M_PI);

		Vector3 ToColor(IntVector3 v) { return MakeVector3(v) / 255.f; }

		/** From the voxels of a body part to its joint. */
		Matrix4 Voxels() { return Matrix4::Scale(-0.1f, -0.1f, 0.1f); }

		/** Whether something of this size may be in the picture. */
		bool IsInView(const Camera &cam, Vector3 center, float radius, float distance) {
			const Vector3 v = cam.ToView(center);
			if (v.z < -radius || v.x * v.x + v.z * v.z > (distance + radius) * (distance + radius))
				return false;
			// the borders of the picture are slanted, so go a little further
			return fabsf(v.x) < v.z * cam.tanX + radius * sqrtf(1.f + cam.tanX * cam.tanX) &&
			       fabsf(v.y) < v.z * cam.tanY + radius * sqrtf(1.f + cam.tanY * cam.tanY);
		}
	} // namespace

	/** What players consist of. */
	struct Bodies::Parts {
		Model head, torso, torsoCrouch, arms, leg, legCrouch, dead;
		Model rifle, smg, shotgun, spade, block, grenade, intel;

		explicit Parts(const Assets &a)
		    : head(a.GetModel(ModelId::Head)), torso(a.GetModel(ModelId::Torso)),
		      torsoCrouch(a.GetModel(ModelId::TorsoCrouch)), arms(a.GetModel(ModelId::Arms)),
		      leg(a.GetModel(ModelId::Leg)), legCrouch(a.GetModel(ModelId::LegCrouch)),
		      dead(a.GetModel(ModelId::Dead)), rifle(a.GetModel(ModelId::Rifle)),
		      smg(a.GetModel(ModelId::Smg)), shotgun(a.GetModel(ModelId::Shotgun)),
		      spade(a.GetModel(ModelId::Spade)), block(a.GetModel(ModelId::Block)),
		      grenade(a.GetModel(ModelId::Grenade)), intel(a.GetModel(ModelId::Intel)) {}

		/** The same as boxes. */
		explicit Parts(const Parts &p)
		    : head(p.head.GetBox()), torso(p.torso.GetBox()), torsoCrouch(p.torsoCrouch.GetBox()),
		      arms(p.arms.GetBox()), leg(p.leg.GetBox()), legCrouch(p.legCrouch.GetBox()),
		      dead(p.dead.GetBox()), rifle(p.rifle.GetBox()), smg(p.smg.GetBox()),
		      shotgun(p.shotgun.GetBox()), spade(p.spade.GetBox()), block(p.block.GetBox()),
		      grenade(p.grenade.GetBox()), intel(p.intel.GetBox()) {}
	};

	struct Bodies::Models {
		Parts near, far;
		Model base;

		explicit Models(const Assets &a)
		    : near(a), far(near), base(a.GetModel(ModelId::Base)) {}
	};

	Bodies::Bodies(const Assets &assets) : models(new Models(assets)) {}
	Bodies::~Bodies() {}

	void Bodies::Update(float dt, World &world) {
		states.resize(world.GetNumPlayerSlots());
		for (std::size_t i = 0; i < states.size(); i++) {
			auto player = world.GetPlayer(static_cast<unsigned int>(i));
			State &state = states[i];
			if (!player) {
				state = State();
				continue;
			}
			const bool sprints = player->GetInput().sprint && player->IsAlive();
			state.sprint =
			  std::max(0.f, std::min(state.sprint + dt * (sprints ? 4.f : -3.f), 1.f));
			state.flash = std::max(state.flash - dt, 0.f);
		}
	}

	float Bodies::GetSprintState(Player &player) const {
		const std::size_t i = static_cast<std::size_t>(player.GetId());
		return i < states.size() ? states[i].sprint : 0.f;
	}

	void Bodies::WeaponFired(Player &player) {
		const std::size_t i = static_cast<std::size_t>(player.GetId());
		if (i < states.size())
			states[i].flash = 0.05f;
	}

	Bodies::Pose Bodies::GetPose(Player &p) {
		const Vector3 front = p.GetFront();
		const float yaw = atan2f(front.y, front.x) + Pi * .5f;
		const float pitch = -atan2f(front.z, sqrtf(front.x * front.x + front.y * front.y));
		const PlayerInput input = p.GetInput();
		const Matrix4 lower =
		  Matrix4::Translate(p.GetOrigin()) * Matrix4::Rotate(MakeVector3(0, 0, 1), yaw);

		Pose pose;
		const float swing = sinf(p.GetWalkAnimationProgress() * Pi * 2.f) * 0.6f;
		const float ahead = Vector3::Dot(p.GetVelocity(), p.GetFront2D()) * 4.f,
		            aside = Vector3::Dot(p.GetVelocity(), p.GetRight()) * 3.f;
		for (int i = 0; i < 2; i++) {
			const float side = i ? -1.f : 1.f;
			pose.legs[i] = lower *
			               Matrix4::Translate(side * -0.25f, input.crouch ? 0.2f : 0.f, -0.1f) *
			               Matrix4::Rotate(MakeVector3(1, 0, 0), side * swing * ahead) *
			               Matrix4::Rotate(MakeVector3(0, 1, 0), side * swing * aside);
		}
		pose.torso = lower * Matrix4::Translate(0.f, 0.f, input.crouch ? -0.55f : -1.f);
		pose.head = pose.torso * Matrix4::Rotate(MakeVector3(1, 0, 0), pitch);

		float armPitch = pitch;
		if (input.sprint)
			armPitch -= .5f;
		if (p.GetTool() == Player::ToolSpade && p.GetWeaponInput().primary)
			armPitch -= (1.f - p.GetSpadeAnimationProgress()) * 0.7f;
		if (armPitch < 0.f)
			armPitch = std::max(armPitch, -Pi * .5f) * .9f;
		pose.arms = pose.torso * Matrix4::Translate(0.f, 0.f, input.crouch ? 0.f : 0.1f) *
		            Matrix4::Rotate(MakeVector3(1, 0, 0), armPitch);
		return pose;
	}

	Vector3 Bodies::GetGrave(World &world, Player &p) {
		// a dead player's own height says nothing about where the ground is
		const Vector3 eye = p.GetEye();
		int z = std::max(static_cast<int>(floorf(eye.z)), 0);
		while (z < 63 && !world.GetMap()->IsSolidWrapped(static_cast<int>(floorf(eye.x)),
		                                                 static_cast<int>(floorf(eye.y)), z))
			z++;
		return MakeVector3(eye.x, eye.y, static_cast<float>(z));
	}

	Vector3 Bodies::GetMuzzle(Player &p) const {
		Vector3 place = MakeVector3(0.35f, -1.85f, -0.125f);
		if (p.GetWeaponType() == SMG_WEAPON)
			place = MakeVector3(0.35f, -1.4f, -0.125f);
		else if (p.GetWeaponType() == SHOTGUN_WEAPON)
			place = MakeVector3(0.35f, -1.55f, -0.15f);
		return (GetPose(p).arms * place).GetXYZ();
	}

	void Bodies::DrawPlayer(ModelRenderer &renderer, World &world, Player &p,
	                        const Parts &parts) const {
		const Vector3 color = ToColor(p.GetColor());
		if (!p.IsAlive()) {
			renderer.Add(parts.dead,
			             Matrix4::Translate(GetGrave(world, p) - MakeVector3(0, 0, .28f)) *
			               Matrix4::Scale(.1f),
			             color);
			return;
		}

		const bool crouch = p.GetInput().crouch;
		const Pose pose = GetPose(p);
		const Matrix4 voxels = Voxels();
		for (const Matrix4 &leg : pose.legs)
			renderer.Add(crouch ? parts.legCrouch : parts.leg, leg * voxels, color);
		renderer.Add(crouch ? parts.torsoCrouch : parts.torso, pose.torso * voxels, color);
		renderer.Add(parts.arms, pose.arms * voxels, color);
		renderer.Add(parts.head, pose.head * voxels, color);

		const Matrix4 hands = pose.arms * Matrix4::Translate(0.35f, -1.f, 0.f);
		const Matrix4 turned = hands * Matrix4::Scale(-0.05f, -0.05f, 0.05f),
		              straight = hands * Matrix4::Scale(0.05f);
		switch (p.GetTool()) {
			case Player::ToolSpade: renderer.Add(parts.spade, turned); break;
			case Player::ToolBlock:
				renderer.Add(parts.block, straight, ToColor(p.GetBlockColor()));
				break;
			case Player::ToolGrenade: renderer.Add(parts.grenade, straight); break;
			case Player::ToolWeapon:
				renderer.Add(p.GetWeaponType() == SMG_WEAPON       ? parts.smg
				             : p.GetWeaponType() == SHOTGUN_WEAPON ? parts.shotgun
				                                                   : parts.rifle,
				             turned);
				break;
		}

		// what they carry on their back
		auto mode = world.GetMode();
		if (mode && mode->ModeType() == IGameMode::m_CTF && p.GetTeamId() < 2) {
			const CTFGameMode::Team &team =
			  static_cast<CTFGameMode &>(*mode).GetTeam(p.GetTeamId());
			if (team.hasIntel && team.carrier == static_cast<unsigned int>(p.GetId()))
				renderer.Add(parts.intel,
				             pose.torso * Matrix4::Translate(0.f, 0.6f, 0.5f) * voxels,
				             ToColor(world.GetTeam(1 - p.GetTeamId()).color));
		}
	}

	void Bodies::DrawObjects(ModelRenderer &renderer, const Camera &cam, World &world,
	                         const SurfaceMap &surface, float distance) const {
		auto mode = world.GetMode();
		if (!mode)
			return;
		auto draw = [&](const Model &model, Vector3 position, float scale, IntVector3 color) {
			if (!IsInView(cam, position, 4.f, distance))
				return;
			renderer.SetLight(surface.LightAt(position - MakeVector3(0.f, 0.f, 0.5f)));
			renderer.Add(model, Matrix4::Translate(position) * Matrix4::Scale(scale),
			             ToColor(color));
		};
		if (mode->ModeType() == IGameMode::m_CTF) {
			CTFGameMode &ctf = static_cast<CTFGameMode &>(*mode);
			for (int i = 0; i < 2; i++) {
				const CTFGameMode::Team &team = ctf.GetTeam(i);
				draw(models->base, team.basePos, .3f, world.GetTeam(i).color);
				if (!ctf.GetTeam(1 - i).hasIntel)
					draw(models->near.intel, team.flagPos, .1f, world.GetTeam(i).color);
			}
		} else {
			TCGameMode &tc = static_cast<TCGameMode &>(*mode);
			for (int i = 0; i < tc.GetNumTerritories(); i++) {
				const TCGameMode::Territory &t = tc.GetTerritory(i);
				draw(models->base, t.pos, .3f,
				     t.ownerTeamId >= 2 ? IntVector3::Make(255, 255, 255)
				                        : world.GetTeam(t.ownerTeamId).color);
			}
		}
	}

	void Bodies::Draw(ModelRenderer &renderer, const Camera &cam, World &world,
	                  const SurfaceMap &surface, int hidden, float distance) const {
		DrawObjects(renderer, cam, world, surface, distance);
		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			auto p = world.GetPlayer(static_cast<unsigned int>(i));
			if (!p || p->IsSpectator() || p->GetId() == hidden ||
			    !IsInView(cam, p->GetEye(), 3.5f, distance))
				continue;
			renderer.SetLight(surface.LightAt(p->GetEye()));
			// Boxes will do where a player is not much higher than 20 pixels.
			const bool far = cam.ToView(p->GetEye()).z * cam.tanY > 28.f;
			DrawPlayer(renderer, world, *p, far ? models->far : models->near);
			if (i < states.size() && states[i].flash > 0.f && p->IsAlive()) {
				renderer.SetLight(MakeVector3(1.f, 1.f, 1.f));
				renderer.AddDot(GetMuzzle(*p), 0.3f, RGBA(255, 210, 120));
			}
		}
	}
} // namespace ps2
