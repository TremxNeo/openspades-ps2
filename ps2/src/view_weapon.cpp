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

// PS2 port of `Sources/Client/ClientPlayer.cpp` (first person parts) and of the
// view skins `Resources/Scripts/Skin/*/View.as` and `BasicViewWeapon.as`.

#include "view_weapon.h"

#include <algorithm>
#include <cmath>

#include <Client/Weapon.h>

using namespace spades;
using namespace spades::client;

namespace ps2 {
	struct ViewWeapon::Models {
		Model arm, upperArm, spade, block, grenade;
		Model rifleBody, rifleMagazine, rifleSight1, rifleSight2;
		Model smgBody, smgMagazine, smgSight1, smgSight2, smgSight3;
		Model shotgunBody, shotgunPump, shotgunSight1, shotgunSight2;

		explicit Models(const Assets &a)
		    : arm(a.GetModel(ModelId::Arm)),
		      upperArm(a.GetModel(ModelId::UpperArm)),
		      spade(a.GetModel(ModelId::Spade)),
		      block(a.GetModel(ModelId::Block)),
		      grenade(a.GetModel(ModelId::Grenade)),
		      rifleBody(a.GetModel(ModelId::RifleBody)),
		      rifleMagazine(a.GetModel(ModelId::RifleMagazine)),
		      rifleSight1(a.GetModel(ModelId::RifleSight1)),
		      rifleSight2(a.GetModel(ModelId::RifleSight2)),
		      smgBody(a.GetModel(ModelId::SmgBody)),
		      smgMagazine(a.GetModel(ModelId::SmgMagazine)),
		      smgSight1(a.GetModel(ModelId::SmgSight1)),
		      smgSight2(a.GetModel(ModelId::SmgSight2)),
		      smgSight3(a.GetModel(ModelId::SmgSight3)),
		      shotgunBody(a.GetModel(ModelId::ShotgunBody)),
		      shotgunPump(a.GetModel(ModelId::ShotgunPump)),
		      shotgunSight1(a.GetModel(ModelId::ShotgunSight1)),
		      shotgunSight2(a.GetModel(ModelId::ShotgunSight2)) {}
	};

	namespace {
		inline Vector3 Apply(const Matrix4 &mat, float x, float y, float z) {
			return (mat * MakeVector3(x, y, z)).GetXYZ();
		}
		inline Matrix4 Rotate(float x, float y, float z, float angle) {
			return Matrix4::Rotate(MakeVector3(x, y, z), angle);
		}
		inline Matrix4 Translate(Vector3 v) { return Matrix4::Translate(v); }
		inline Matrix4 Translate(float x, float y, float z) { return Matrix4::Translate(x, y, z); }
		inline float Clamp01(float v) { return std::max(0.f, std::min(1.f, v)); }

		// rotates gun matrix to ensure the sight is in
		// the center of screen (0, ?, 0).
		Matrix4 AdjustToAlignSight(Matrix4 mat, Vector3 sightPos, float fade) {
			Vector3 p = (mat * sightPos).GetXYZ();
			mat = Rotate(0.f, 0.f, 1.f, atanf(p.x / p.y) * fade) * mat;
			mat = Rotate(-1.f, 0.f, 0.f, atanf(p.z / p.y) * fade) * mat;
			return mat;
		}

		void SoftLimit(float &v, float minLimit, float maxLimit) {
			float transition = (maxLimit - minLimit) * 0.5f;
			if (v < minLimit) {
				float strength = std::min(1.f, (minLimit - v) / transition);
				v = Mix(v, minLimit, strength);
			}
			if (v > maxLimit) {
				float strength = std::min(1.f, (v - maxLimit) / transition);
				v = Mix(v, maxLimit, strength);
			}
		}
	} // namespace

	ViewWeapon::ViewWeapon(const Assets &assets, Audio &audio)
	    : models(new Models(assets)), audio(audio) {
		viewWeaponOffset = lastFront = muzzle = MakeVector3(0, 0, 0);
	}
	ViewWeapon::~ViewWeapon() {}

	void ViewWeapon::Reset(Player &player) {
		currentTool = player.GetTool();
		sprintState = aimDownState = toolRaiseState = sprintStateSmooth = 0.f;
		localFireVibration = 0.f;
		viewWeaponOffset = MakeVector3(0, 0, 0);
		lastFront = player.GetFront();
	}

#pragma mark - ClientPlayer

	void ViewWeapon::Update(float dt, Player &player) {
		const PlayerInput input = player.GetInput();
		const WeaponInput weaponInput = player.GetWeaponInput();

		if (input.sprint && player.IsAlive())
			sprintState = std::min(1.f, sprintState + dt * 4.f);
		else
			sprintState = std::max(0.f, sprintState - dt * 3.f);

		if (weaponInput.secondary && player.IsToolWeapon() && player.IsAlive())
			aimDownState = std::min(1.f, aimDownState + dt * 8.f);
		else
			aimDownState = std::max(0.f, aimDownState - dt * 3.f);

		if (currentTool == player.GetTool()) {
			toolRaiseState = Clamp01(toolRaiseState + dt * 4.f);
		} else {
			toolRaiseState -= dt * 4.f;
			if (toolRaiseState < 0.f) {
				toolRaiseState = 0.f;
				currentTool = player.GetTool();

				// play tool change sound
				SoundId id = SoundId::SpadeRaise;
				switch (currentTool) {
					case Player::ToolSpade: id = SoundId::SpadeRaise; break;
					case Player::ToolBlock: id = SoundId::BlockRaise; break;
					case Player::ToolGrenade: id = SoundId::GrenadeRaise; break;
					case Player::ToolWeapon:
						switch (player.GetWeapon().GetWeaponType()) {
							case RIFLE_WEAPON: id = SoundId::RifleRaise; break;
							case SMG_WEAPON: id = SoundId::SmgRaise; break;
							case SHOTGUN_WEAPON: id = SoundId::ShotgunRaise; break;
						}
						break;
				}
				audio.PlayLocal(id, .4f);
			}
		}

		{
			const Vector3 vel = player.GetVelocity();
			const Vector3 front = player.GetFront();
			const Vector3 right = player.GetRight();
			const Vector3 up = player.GetUp();

			// Offset the view weapon according to the player movement
			viewWeaponOffset.x += Vector3::Dot(vel, right) * dt;
			viewWeaponOffset.y -= Vector3::Dot(vel, front) * dt;
			viewWeaponOffset.z += Vector3::Dot(vel, up) * dt;

			// Offset the view weapon according to the camera movement
			const Vector3 diff = front - lastFront;
			viewWeaponOffset.x += Vector3::Dot(diff, right) * 0.05f;
			viewWeaponOffset.z += Vector3::Dot(diff, up) * 0.05f;
			lastFront = front;

			if (dt > 0.f)
				viewWeaponOffset *= powf(.02f, dt);

			// Limit the movement
			SoftLimit(viewWeaponOffset.x, -0.06f, 0.06f);
			SoftLimit(viewWeaponOffset.y, -0.06f, 0.06f);
			SoftLimit(viewWeaponOffset.z, -0.06f, 0.06f);

			// When the player is aiming down the sight, the weapon's movement
			// must be restricted so that other parts of the weapon don't
			// cover the ironsight.
			if (currentTool == Player::ToolWeapon && weaponInput.secondary) {
				if (dt > 0.f)
					viewWeaponOffset *= powf(.01f, dt);
				const float limitX = .003f;
				const float limitY = .003f;
				SoftLimit(viewWeaponOffset.x, -limitX, limitX);
				SoftLimit(viewWeaponOffset.z, 0, limitY);
			}
		}

		// BasicViewWeapon::Update
		localFireVibration = std::max(0.f, localFireVibration - dt * 10.f);
		float sprintStateSS = SmoothStep(sprintState);
		sprintStateSS *= sprintStateSS;
		if (sprintStateSS > sprintStateSmooth)
			sprintStateSmooth += (sprintStateSS - sprintStateSmooth) * (1.f - powf(0.001f, dt));
		else
			sprintStateSmooth = sprintStateSS;
	}

	float ViewWeapon::GetZoom(Player &player) const {
		if (!player.IsToolWeapon() || !player.IsAlive())
			return 1.f;
		float delta = .8f;
		switch (player.GetWeapon().GetWeaponType()) {
			case SMG_WEAPON: delta = .8f; break;
			case RIFLE_WEAPON: delta = 1.4f; break;
			case SHOTGUN_WEAPON: delta = .4f; break;
		}
		return 1.f + (3.f - 2.f * powf(aimDownState, 1.5f)) * powf(aimDownState, 3.f) * delta;
	}

	void ViewWeapon::Draw(ModelRenderer &renderer, Player &player, float worldTime) {
		Pose pose;
		pose.player = &player;
		pose.renderer = &renderer;
		pose.leftHand = pose.rightHand = MakeVector3(0, 0, 0);
		pose.aimSmooth = SmoothStep(aimDownState);
		pose.eyeMatrix = Matrix4::FromAxis(-player.GetRight(), player.GetFront(), -player.GetUp(),
		                                   player.GetEye());

		float putdown = 1.f - toolRaiseState;
		putdown *= putdown;
		putdown = std::min(1.f, putdown * 1.5f);
		pose.raiseState = 1.f - putdown;

		pose.swing = viewWeaponOffset;
		// bobbing
		{
			float sp = 1.f - aimDownState;
			sp *= .3f;
			sp *= std::min(1.f, player.GetVelocity().GetLength() * 5.f);
			const float phase = player.GetWalkAnimationProgress() * static_cast<float>(M_PI) * 2.f;
			pose.swing.x += sinf(phase) * 0.013f * sp;
			float vl = cosf(phase);
			vl *= vl;
			pose.swing.z += vl * 0.018f * sp;
		}
		// slow pulse
		{
			const float sp = 1.f - aimDownState;
			const float vl = sinf(worldTime);
			pose.swing.x += vl * 0.001f * sp;
			pose.swing.y += vl * 0.0007f * sp;
			pose.swing.z += vl * 0.003f * sp;
		}

		switch (currentTool) {
			case Player::ToolSpade: DrawSpade(pose); break;
			case Player::ToolBlock: DrawBlock(pose); break;
			case Player::ToolGrenade: DrawGrenade(pose); break;
			case Player::ToolWeapon:
				switch (player.GetWeapon().GetWeaponType()) {
					case RIFLE_WEAPON: DrawRifle(pose); break;
					case SMG_WEAPON: DrawSmg(pose); break;
					case SHOTGUN_WEAPON: DrawShotgun(pose); break;
				}
				break;
		}

		DrawArms(pose);
	}

	void ViewWeapon::DrawArms(const Pose &pose) {
		if (pose.leftHand.GetPoweredLength() <= 0.001f ||
		    pose.rightHand.GetPoweredLength() <= 0.001f)
			return;

		const Vector3 color = MakeVector3(pose.player->GetColor()) / 255.f;
		const float armlen = 0.5f;

		const Vector3 shoulders[] = {{0.4f, 0.0f, 0.25f}, {-0.4f, 0.0f, 0.25f}};
		const Vector3 hands[] = {pose.leftHand, pose.rightHand};
		const Vector3 benddirs[] = {{0.5f, 0.2f, 0.f}, {-0.5f, 0.2f, 0.f}};
		for (int i = 0; i < 2; i++) {
			const Vector3 shoulder = shoulders[i];
			const Vector3 hand = hands[i];

			const float len2 = (hand - shoulder).GetPoweredLength();
			// len2/4 + x^2 = armlen^2
			const float bendlen = sqrtf(std::max(armlen * armlen - len2 * .25f, 0.f));

			Vector3 bend = Vector3::Cross(benddirs[i], hand - shoulder);
			bend = bend.Normalize();
			if (bend.z < 0.f)
				bend.z = -bend.z;

			Vector3 elbow = (hand + shoulder) * .5f;
			elbow += bend * bendlen;

			auto limb = [&](const Model &model, Vector3 from, Vector3 to) {
				Vector3 axes[3];
				axes[2] = (to - from).Normalize();
				axes[0] = MakeVector3(0, 0, 1);
				axes[1] = Vector3::Cross(axes[2], axes[0]).Normalize();
				axes[0] = Vector3::Cross(axes[1], axes[2]).Normalize();
				const Matrix4 mat =
				  Matrix4::FromAxis(axes[0], axes[1], axes[2], from) * Matrix4::Scale(.05f);
				pose.renderer->Add(model, pose.eyeMatrix * mat, color);
			};
			limb(models->arm, elbow, hand);
			limb(models->upperArm, shoulder, elbow);
		}
	}

#pragma mark - Spade/View.as

	void ViewWeapon::DrawSpade(Pose &pose) {
		Player &p = *pose.player;
		Matrix4 mat = Matrix4::Scale(0.033f);

		const WeaponInput input = p.GetWeaponInput();
		if (p.GetTool() == Player::ToolSpade && input.primary) {
			// bash
			const float per = 1.f - p.GetSpadeAnimationProgress();
			mat = Rotate(1.f, 0.f, 0.f, per * 1.7f) * mat;
			mat = Translate(0.f, per * 0.3f, 0.f) * mat;
		} else if (p.GetTool() == Player::ToolSpade && input.secondary) {
			const bool first = p.IsFirstDig();
			float per = p.GetDigAnimationProgress();

			// some tunes
			const float readyFront = -0.8f;
			const float digAngle = 0.6f;
			const float readyAngle = 0.6f;

			float angle;
			float front = readyFront;
			float side = 1.f;

			if (per < 0.5f) {
				if (first) {
					// bringing to the dig position
					per = 4.f * per * per;
					angle = per * readyAngle;
					side = per;
					front = per * readyFront;
				} else {
					// soon after digging
					angle = readyAngle;
					per = (0.5f - per) / 0.5f;
					per *= per;
					per *= per;
					angle += per * digAngle;
					front += per * 2.0f;
				}
			} else {
				per = (per - 0.5f) / 0.5f;
				per = 1.f - (1.f - per) * (1.f - per);
				angle = readyAngle + per * digAngle;
				front += per * 2.f;
			}

			mat = Rotate(1.f, 0.f, 0.f, angle) * mat;
			mat = Rotate(0.f, 0.f, 1.f, front * 0.15f) * mat;

			side *= 0.3f;
			front *= 0.1f;

			mat = Translate(side, front, front * 0.2f) * mat;
		}

		if (sprintStateSmooth > 0.f || pose.raiseState < 1.f) {
			const float per = std::max(sprintStateSmooth, 1.f - pose.raiseState);
			mat = Rotate(0.f, 1.f, 0.f, per * 1.3f) * mat;
			mat = Translate(MakeVector3(0.3f, -0.4f, -0.1f) * per) * mat;
		}

		mat = Translate(0.f, (1.f - pose.raiseState) * -0.3f, 0.f) * mat;

		mat = Translate(-0.3f, 0.7f, 0.3f) * mat;
		mat = Translate(pose.swing) * mat;

		pose.leftHand = Apply(mat, 0.f, 0.f, 7.f);
		pose.rightHand = Apply(mat, 0.f, 0.f, -2.f);

		pose.renderer->Add(models->spade, pose.eyeMatrix * mat);
	}

#pragma mark - Block/View.as

	void ViewWeapon::DrawBlock(Pose &pose) {
		Player &p = *pose.player;
		if (p.GetTool() != Player::ToolBlock || !p.IsReadyToUseTool()) {
			// not ready
			pose.leftHand = MakeVector3(0.5f, 0.5f, 0.6f);
			pose.rightHand = MakeVector3(-0.5f, 0.5f, 0.6f);
			return;
		}

		Matrix4 mat = Matrix4::Scale(0.033f);

		if (sprintStateSmooth > 0.f) {
			mat = Rotate(0.f, 0.f, 1.f, sprintStateSmooth * -0.3f) * mat;
			mat = Translate(MakeVector3(0.1f, -0.4f, -0.05f) * sprintStateSmooth) * mat;
		}

		mat = Translate(-0.3f, 0.7f, 0.3f) * mat;
		mat = Translate(pose.swing) * mat;

		mat = Translate(MakeVector3(-0.1f, -0.3f, 0.2f) * (1.f - pose.raiseState)) * mat;

		pose.leftHand = Apply(mat, 5.f, -1.f, 4.f);
		pose.rightHand = Apply(mat, -5.5f, 3.f, -5.f);

		pose.renderer->Add(models->block, pose.eyeMatrix * mat,
		                   MakeVector3(p.GetBlockColor()) / 255.f);
	}

#pragma mark - Grenade/View.as

	void ViewWeapon::DrawGrenade(Pose &pose) {
		Player &p = *pose.player;
		const float readyState = 1.f - p.GetTimeToNextGrenade() / 0.5f;
		const float cookTime = p.GetWeaponInput().primary ? p.GetGrenadeCookTime() : 0.f;

		Matrix4 mat = Matrix4::Scale(0.033f);

		if (readyState > 0.9999f) {
			float bring = 0.f;
			float pin = 0.f;
			float side = 0.f;

			bring = std::min((readyState - 1.f) * 2.f, 1.f);
			bring = 1.f - bring;
			bring = 1.f - bring * bring;

			if (cookTime > 0.0001f) {
				pin = std::min(cookTime * 8.f, 2.f);

				if (pin > 1.f) {
					side += pin - 1.f;
					bring -= (pin - 1.f) * 2.f;
				}
			}

			if (sprintStateSmooth > 0.f) {
				mat = Rotate(0.f, 0.f, 1.f, sprintStateSmooth * -0.3f) * mat;
				mat = Translate(MakeVector3(0.1f, -0.2f, -0.05f) * sprintStateSmooth) * mat;
			}
			mat = Translate(-0.3f - side * 0.8f, 0.8f - bring * 0.1f, 0.45f - bring * 0.15f) * mat;

			mat = Translate(MakeVector3(-0.1f, -0.3f, 0.1f) * (1.f - pose.raiseState)) * mat;

			mat = Translate(pose.swing) * mat;

			pose.leftHand = Apply(mat, 10.f, -1.f, 10.f);
			pose.rightHand = Apply(mat, -3.f, 1.f, 5.f);

			const Vector3 leftHand2 = Apply(mat, 2.f, 1.f, -2.f);
			const Vector3 leftHand3 = Apply(mat, 8.f, -1.f, 10.f);

			if (pin < 1.f)
				pose.leftHand = Mix(pose.leftHand, leftHand2, pin);
			else
				pose.leftHand = Mix(leftHand2, leftHand3, pin - 1.f);

			pose.renderer->Add(models->grenade, pose.eyeMatrix * mat);
		} else {
			// throwing
			const float per = std::min(readyState * 3.f, 1.f);

			// left hand shouldn't be visible
			pose.leftHand = MakeVector3(0.5f, 0.5f, 0.6f);

			float p2 = per - 0.6f;
			p2 = 0.9f - p2 * p2 * 2.5f;
			pose.rightHand = MakeVector3(-0.2f, p2, -0.9f + per * 1.8f);
		}
	}

#pragma mark - BasicViewWeapon.as

	Matrix4 ViewWeapon::GetWeaponMatrix(const Pose &pose, float zPos) const {
		Matrix4 mat = Matrix4::Identity();
		if (sprintStateSmooth > 0.f) {
			mat = Rotate(0.f, 1.f, 0.f, sprintStateSmooth * -0.1f) * mat;
			mat = Rotate(1.f, 0.f, 0.f, sprintStateSmooth * 0.3f) * mat;
			mat = Rotate(0.f, 0.f, 1.f, sprintStateSmooth * -0.55f) * mat;
			mat = Translate(MakeVector3(0.23f, -0.05f, 0.15f) * sprintStateSmooth) * mat;
		}

		if (pose.raiseState < 1.f) {
			const float putdown = 1.f - pose.raiseState;
			mat = Rotate(0.f, 0.f, 1.f, putdown * -1.3f) * mat;
			mat = Rotate(0.f, 1.f, 0.f, putdown * 0.2f) * mat;
			mat = Translate(MakeVector3(0.1f, -0.3f, 0.1f) * putdown) * mat;
		}

		const float motion = 1.f - pose.aimSmooth * 0.4f;
		Vector3 trans = MakeVector3(-0.13f * (1.f - pose.aimSmooth), 0.5f, zPos);
		trans += pose.swing * motion;

		// recoil
		const float vib = localFireVibration;
		const Vector3 hip = MakeVector3(sinf(vib * static_cast<float>(M_PI) * 2.f) * 0.008f * motion,
		                                vib * (vib - 1.f) * 0.14f * motion,
		                                vib * (1.f - vib) * 0.03f * motion);
		const Vector3 ads = MakeVector3(0.f, vib * (vib - 1.f) * vib * 0.3f * motion, 0.f);
		trans += Mix(hip, ads, pose.aimSmooth);

		return Translate(trans) * mat;
	}

	void ViewWeapon::HitWithSpade() { localFireVibration = 1.f; }

	void ViewWeapon::WeaponFired(Player &player, bool outdoors) {
		localFireVibration = 1.f;

		SoundParam loud, soft;
		loud.volume = 8.f;
		soft.volume = 0.7f;
		switch (player.GetWeapon().GetWeaponType()) {
			case RIFLE_WEAPON:
				audio.PlayLocal(SoundId::RifleFire, .2f, loud);
				audio.PlayLocal(SoundId::RifleFireStereo, 0.f, soft);
				audio.PlayLocal(outdoors ? SoundId::RifleAmbienceLarge : SoundId::RifleAmbienceSmall,
				                0.f, soft);
				break;
			case SMG_WEAPON: {
				const int variant = SampleRandomInt(0, 3);
				audio.PlayLocal(
				  static_cast<SoundId>(static_cast<int>(SoundId::SmgFire1) + variant), .2f, loud);
				audio.PlayLocal(outdoors ? SoundId::SmgAmbienceLarge : SoundId::SmgAmbienceSmall,
				                0.f, soft);
				break;
			}
			case SHOTGUN_WEAPON:
				audio.PlayLocal(SoundId::ShotgunFire, .2f, loud);
				audio.PlayLocal(SoundId::ShotgunFireStereo, 0.f, soft);
				audio.PlayLocal(outdoors ? SoundId::ShotgunAmbienceLarge
				                         : SoundId::ShotgunAmbienceSmall,
				                0.f, soft);
				break;
		}
	}

	void ViewWeapon::ReloadingWeapon(Player &player) {
		SoundParam param;
		param.volume = 0.5f; // 0.2 on the desktop, but nothing there is clipped to 1
		switch (player.GetWeapon().GetWeaponType()) {
			case RIFLE_WEAPON: audio.PlayLocal(SoundId::RifleReload, .2f, param); break;
			case SMG_WEAPON: audio.PlayLocal(SoundId::SmgReload, .2f, param); break;
			case SHOTGUN_WEAPON: audio.PlayLocal(SoundId::ShotgunReload, .2f, param); break;
		}
	}

	void ViewWeapon::ReloadedWeapon(Player &player) {
		SoundParam param;
		param.volume = 0.5f;
		if (player.GetWeapon().GetWeaponType() == SHOTGUN_WEAPON)
			audio.PlayLocal(SoundId::ShotgunCock, .2f, param);
	}

#pragma mark - Rifle/View.as

	void ViewWeapon::DrawRifle(Pose &pose) {
		Weapon &weapon = pose.player->GetWeapon();
		const Matrix4 weaponMatrix = GetWeaponMatrix(pose, 0.2f - pose.aimSmooth * 0.0520f);
		muzzle = Apply(pose.eyeMatrix * weaponMatrix, 0.f, 0.7f, -0.05f);

		Matrix4 mat = weaponMatrix * Matrix4::Scale(0.033f);

		const bool reloading = weapon.IsReloading();
		float reload = weapon.GetReloadProgress();
		Vector3 leftHand = Apply(mat, 1.f, 6.f, 1.f);
		Vector3 rightHand = Apply(mat, 0.f, -8.f, 2.f);

		const Vector3 leftHand2 = Apply(mat, 5.f, -10.f, 4.f);
		const Vector3 rightHand3 = Apply(mat, -2.f, -7.f, -4.f);
		const Vector3 rightHand4 = Apply(mat, -3.f, -4.f, -6.f);

		if (pose.aimSmooth > 0.8f)
			mat = AdjustToAlignSight(mat, MakeVector3(0.f, 16.f, -4.6f),
			                         (pose.aimSmooth - 0.8f) / 0.2f);

		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		pose.renderer->Add(models->rifleBody,
		                   weapMatrix * Matrix4::Scale(0.5f) * Translate(-0.5f, 0.f, 0.f));

		// draw sights
		pose.renderer->Add(models->rifleSight1, weapMatrix * Translate(0.0125f, -8.f, -4.5f) *
		                                          Matrix4::Scale(0.025f)); // rear
		pose.renderer->Add(models->rifleSight2, weapMatrix * Translate(0.025f, 16.f, -4.575f) *
		                                          Matrix4::Scale(0.05f)); // front pin

		// magazine/reload action
		mat *= Translate(0.f, 1.f, 1.f);
		reload *= 2.5f;
		if (reloading) {
			if (reload < 0.1f) {
				// move hand to magazine
				const float per = reload / 0.1f;
				leftHand = Mix(leftHand, Apply(mat, 0.f, 0.f, 4.f), SmoothStep(per));
			} else if (reload < 0.7f) {
				// magazine release
				float per = (reload - 0.1f) / 0.6f;
				if (per < 0.2f) {
					// non-smooth pull out
					per *= 4.0f;
					per -= 0.4f;
					per = std::max(0.f, std::min(0.2f, per));
				}
				if (per > 0.5f) {
					// when per = 0.5f, the hand no longer holds the magazine,
					// so the free fall starts
					per += per - 0.5f;
				}
				mat *= Translate(0.f, 0.f, per * per * 10.f);

				leftHand = Apply(mat, 0.f, 0.f, 4.f);
				if (per > 0.5f) {
					per = (per - 0.5f);
					leftHand = Mix(leftHand, leftHand2, SmoothStep(per));
				}
			} else if (reload < 1.4f) {
				// insert magazine
				float per = (1.4f - reload) / 0.7f;
				if (per < 0.3f) {
					// non-smooth insertion
					per *= 4.f;
					per -= 0.4f;
					per = std::max(0.f, std::min(0.3f, per));
				}

				mat *= Translate(0.f, 0.f, per * per * 10.f);
				leftHand = Apply(mat, 0.f, 0.f, 4.f);
			} else if (reload < 1.9f) {
				// move the left hand to the original position
				// and start doing something with the right hand
				const float per = (reload - 1.4f) / 0.5f;
				const Vector3 orig = leftHand;
				leftHand = Apply(mat, 0.f, 0.f, 4.f);
				leftHand = Mix(leftHand, orig, SmoothStep(per));
				rightHand = Mix(rightHand, rightHand3, SmoothStep(per));
			} else if (reload < 2.2f) {
				const float per = (reload - 1.9f) / 0.3f;
				rightHand = Mix(rightHand3, rightHand4, SmoothStep(per));
			} else {
				const float per = (reload - 2.2f) / 0.3f;
				rightHand = Mix(rightHand4, rightHand, SmoothStep(per));
			}
		}

		pose.renderer->Add(models->rifleMagazine, pose.eyeMatrix * mat);

		pose.leftHand = leftHand;
		pose.rightHand = rightHand;
	}

#pragma mark - SMG/View.as

	void ViewWeapon::DrawSmg(Pose &pose) {
		Weapon &weapon = pose.player->GetWeapon();
		const Matrix4 weaponMatrix = GetWeaponMatrix(pose, 0.2f - pose.aimSmooth * 0.038f);
		muzzle = Apply(pose.eyeMatrix * weaponMatrix, 0.f, 0.35f, -0.05f);

		Matrix4 mat = weaponMatrix * Matrix4::Scale(0.033f);

		const bool reloading = weapon.IsReloading();
		float reload = weapon.GetReloadProgress();
		Vector3 leftHand = Apply(mat, 1.f, 6.f, 1.f);
		const Vector3 rightHand = Apply(mat, 0.f, -8.f, 4.f);

		const Vector3 leftHand2 = Apply(mat, 5.f, -10.f, 4.f);
		const Vector3 leftHand3 = Apply(mat, 1.f, 6.f, -4.f);
		const Vector3 leftHand4 = Apply(mat, 1.f, 9.f, -6.f);

		if (pose.aimSmooth > 0.8f)
			mat = AdjustToAlignSight(mat, MakeVector3(0.f, 5.f, -4.9f),
			                         (pose.aimSmooth - 0.8f) / 0.2f);

		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		pose.renderer->Add(models->smgBody, weapMatrix);

		// draw sights
		pose.renderer->Add(models->smgSight1, weapMatrix * Translate(0.05f, 5.f, -4.85f) *
		                                        Matrix4::Scale(0.1f)); // front
		pose.renderer->Add(models->smgSight3, weapMatrix * Translate(0.025f, 5.f, -4.875f) *
		                                        Matrix4::Scale(0.05f)); // front pin
		pose.renderer->Add(models->smgSight2, weapMatrix * Translate(0.04f, -9.f, -4.9f) *
		                                        Matrix4::Scale(0.08f)); // rear

		// magazine/reload action
		mat *= Translate(0.f, 3.f, 1.f);
		reload *= 2.5f;
		if (reloading) {
			if (reload < 0.7f) {
				// magazine release
				const float per = reload / 0.7f;
				mat *= Translate(0.f, 0.f, per * per * 50.f);
				leftHand = Mix(leftHand, leftHand2, SmoothStep(per));
			} else if (reload < 1.4f) {
				// insert magazine
				float per = (1.4f - reload) / 0.7f;
				if (per < 0.3f) {
					// non-smooth insertion
					per *= 4.f;
					per -= 0.4f;
					per = std::max(0.f, std::min(0.3f, per));
				}

				mat *= Translate(0.f, 0.f, per * per * 10.f);
				leftHand = Apply(mat, 0.f, 0.f, 4.f);
			} else if (reload < 1.9f) {
				// move the left hand to the original position
				// and start doing something with the right hand
				const float per = (reload - 1.4f) / 0.5f;
				leftHand = Apply(mat, 0.f, 0.f, 4.f);
				leftHand = Mix(leftHand, leftHand3, SmoothStep(per));
			} else if (reload < 2.2f) {
				const float per = (reload - 1.9f) / 0.3f;
				leftHand = Mix(leftHand3, leftHand4, SmoothStep(per));
			} else {
				const float per = (reload - 2.2f) / 0.3f;
				leftHand = Mix(leftHand4, leftHand, SmoothStep(per));
			}
		}

		pose.renderer->Add(models->smgMagazine, pose.eyeMatrix * mat);

		pose.leftHand = leftHand;
		pose.rightHand = rightHand;
	}

#pragma mark - Shotgun/View.as

	void ViewWeapon::DrawShotgun(Pose &pose) {
		Weapon &weapon = pose.player->GetWeapon();
		const float readyState = 1.f - weapon.TimeToNextFire() / weapon.GetDelay();
		const int ammo = weapon.GetAmmo(), clipSize = weapon.GetClipSize();
		const Matrix4 weaponMatrix = GetWeaponMatrix(pose, 0.2f - pose.aimSmooth * 0.0535f);
		muzzle = Apply(pose.eyeMatrix * weaponMatrix, 0.f, 0.35f, -0.1f);

		Matrix4 mat = weaponMatrix * Matrix4::Scale(0.033f);

		const bool reloading = weapon.IsReloading();
		float reload = weapon.GetReloadProgress();
		const Vector3 rightHand = Apply(mat, 0.f, -8.f, 2.f);

		const Vector3 leftHand2 = Apply(mat, 5.f, -10.f, 4.f);
		const Vector3 leftHand3 = Apply(mat, 1.f, 1.f, 2.f);

		if (pose.aimSmooth > 0.8f)
			mat = AdjustToAlignSight(mat, MakeVector3(0.f, 8.5f, -4.4f),
			                         (pose.aimSmooth - 0.8f) / 0.2f);

		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		pose.renderer->Add(models->shotgunBody, weapMatrix);

		// draw sights
		pose.renderer->Add(models->shotgunSight2, weapMatrix * Translate(0.025f, -9.f, -4.4f) *
		                                            Matrix4::Scale(0.05f)); // rear
		pose.renderer->Add(models->shotgunSight1, weapMatrix * Translate(0.025f, 8.5f, -4.4f) *
		                                            Matrix4::Scale(0.05f)); // front pin

		// reload action
		reload *= 0.5f;
		Vector3 leftHand = Apply(mat, 0.f, 4.f, 2.f);

		if (reloading) {
			if (reload < 0.2f)
				leftHand = Mix(leftHand, leftHand2, SmoothStep(reload / 0.2f));
			else if (reload < 0.35f)
				leftHand = Mix(leftHand2, leftHand3, SmoothStep((reload - 0.2f) / 0.15f));
			else if (reload < 0.5f)
				leftHand = Mix(leftHand3, leftHand, SmoothStep((reload - 0.35f) / 0.15f));
		}

		// motion blending parameter
		float cockFade = 1.f;
		if (reloading) {
			if (reload < 0.25f || ammo < (clipSize - 1))
				cockFade = 0.f;
			else
				cockFade = std::min((reload - 0.25f) * 10.f, 1.f);
		}

		if (cockFade > 0.f) {
			float cock = 0.f;
			float tim = 1.f - readyState;
			if (tim < 0.f) {
				// might be right after reloading
				if (ammo >= clipSize && reload > 0.5f && reload < 1.f) {
					tim = reload - 0.5f;
					if (tim < 0.05f)
						cock = 0.f;
					else if (tim < 0.12f)
						cock = (tim - 0.05f) / 0.07f;
					else if (tim < 0.26f)
						cock = 1.f;
					else if (tim < 0.36f)
						cock = 1.f - (tim - 0.26f) / 0.1f;
				}
			} else if (tim < 0.2f) {
				cock = 0.f;
			} else if (tim < 0.3f) {
				cock = (tim - 0.2f) / 0.1f;
			} else if (tim < 0.42f) {
				cock = 1.f;
			} else if (tim < 0.52f) {
				cock = 1.f - (tim - 0.42f) / 0.1f;
			}

			cock *= cockFade;
			mat = mat * Translate(0.f, cock * -1.5f, 0.f);

			leftHand = Mix(leftHand, Apply(mat, 0.f, 4.f, 2.f), cockFade);
		}

		pose.renderer->Add(models->shotgunPump, pose.eyeMatrix * mat);

		pose.leftHand = leftHand;
		pose.rightHand = rightHand;
	}
} // namespace ps2
