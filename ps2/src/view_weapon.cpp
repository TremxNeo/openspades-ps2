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
// view skins `Resources/Scripts/Skin/*/View.as` and `BasicViewWeapon.as`, as they are in
// ZeroSpades: springs move what is held. Its README credits PTrooper with that.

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
		Model shotgunBody, shotgunPump, shotgunSight1, shotgunSight2, shotgunShell;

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
		      shotgunSight2(a.GetModel(ModelId::ShotgunSight2)),
		      shotgunShell(a.GetModel(ModelId::ShotgunShell)) {}
	};

	namespace {
		inline Vector3 Apply(const Matrix4 &mat, float x, float y, float z) {
			return (mat * MakeVector3(x, y, z)).GetXYZ();
		}
		inline Vector3 Apply(const Matrix4 &mat, Vector3 v) { return (mat * v).GetXYZ(); }
		inline Matrix4 Rotate(float x, float y, float z, float angle) {
			return Matrix4::Rotate(MakeVector3(x, y, z), angle);
		}
		inline Matrix4 Translate(Vector3 v) { return Matrix4::Translate(v); }
		inline Matrix4 Translate(float x, float y, float z) { return Matrix4::Translate(x, y, z); }
		/** `Matrix4::FromEulerAngles` of ZeroSpades. */
		inline Matrix4 Turn(Vector3 angles) {
			return Rotate(0.f, 0.f, 1.f, angles.z) * Rotate(0.f, 1.f, 0.f, angles.y) *
			       Rotate(1.f, 0.f, 0.f, angles.x);
		}
		/** How far `v` is on the way from `from` to `to`, smoothly. */
		inline float Way(float v, float from, float to) {
			return SmoothStep(std::max(0.f, std::min((v - from) / (to - from), 1.f)));
		}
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
		viewWeaponOffset = lastFront = muzzle = eject = swing = lastLeftHand = MakeVector3(0, 0, 0);
	}
	ViewWeapon::~ViewWeapon() {}

	void ViewWeapon::Spring::Update(float dt) {
		constexpr float Step = 1.f / 240.f;
		for (float left = std::min(dt, 0.1f); left > 0.f; left -= Step) {
			const float t = std::min(left, Step);
			velocity += (desired - position) * strength * t;
			velocity -= velocity * damping * t;
			position += velocity * t;
		}
	}

	void ViewWeapon::StopSprings() {
		for (Spring *s : {&sideways, &upwards, &reloadPitch, &reloadRoll, &reloadBack, &recoilUp,
		                  &recoilBack, &recoilTurn, &bash, &dig, &digAside, &place})
			s->Stop();
		lowered.Stop(1.f);
		lastReload = 100.f;
		lastWait = lastBash = lastPlace = 0.f;
	}

	void ViewWeapon::Reset(Player &player) {
		currentTool = player.GetTool();
		sprintState = aimDownState = toolRaiseState = lastSprint = lastRaised = 0.f;
		viewWeaponOffset = swing = lastLeftHand = MakeVector3(0, 0, 0);
		lastFront = player.GetFront();
		sprint.Stop();
		StopSprings();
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
				StopSprings();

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
			SoftLimit(viewWeaponOffset.x, -0.006f, 0.006f);
			SoftLimit(viewWeaponOffset.y, -0.006f, 0.006f);
			SoftLimit(viewWeaponOffset.z, -0.006f, 0.006f);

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

		UpdateSwing(dt, player);

		// Once something starts to move, a spring does the rest.
		const float raised = 1.f - std::min((1.f - toolRaiseState) * (1.f - toolRaiseState) * 1.5f, 1.f);
		sprint.desired = sprintState >= 1.f || sprintState > lastSprint ? 1.f : 0.f;
		lowered.desired = raised >= 1.f || raised > lastRaised ? 0.f : 1.f;
		lastSprint = sprintState;
		lastRaised = raised;
		sideways.velocity += swing.x * 120.f * dt;
		upwards.velocity += swing.z * 120.f * dt;
		for (Spring *s : {&sprint, &lowered, &sideways, &upwards})
			s->Update(dt);

		if (currentTool != player.GetTool())
			return; // it is put away
		switch (currentTool) {
			case Player::ToolWeapon: UpdateGun(dt, player.GetWeapon()); break;
			case Player::ToolSpade:
				UpdateSpade(player);
				for (Spring *s : {&bash, &dig, &digAside})
					s->Update(dt);
				break;
			case Player::ToolBlock: {
				const float wait = std::max(player.GetTimeToNextBlock() * 2.f, 0.f);
				if (wait > lastPlace + 0.3f)
					place.velocity += 15.f; // it has been placed
				lastPlace = wait;
				place.Update(dt);
				break;
			}
			case Player::ToolGrenade: break;
		}
	}

	void ViewWeapon::UpdateSwing(float, Player &player) {
		swing = viewWeaponOffset;
		// bobbing
		const Vector3 vel = player.GetVelocity();
		const float hip = 1.f - aimDownState;
		const float walk =
		  hip * 0.3f * std::min(1.f, (vel.x * vel.x + vel.y * vel.y) * 50.f);
		const float phase = player.GetWalkAnimationProgress() * static_cast<float>(M_PI) * 2.f;
		const float down = cosf(phase);
		swing.x += sinf(phase) * 0.013f * walk;
		swing.z += down * down * 0.018f * walk;
		// slow pulse
		const float breath = sinf(player.GetWorld().GetTime()) * hip;
		swing += MakeVector3(0.001f, 0.0007f, 0.003f) * breath;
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

	void ViewWeapon::Draw(ModelRenderer &renderer, Player &player) {
		Pose pose;
		pose.player = &player;
		pose.renderer = &renderer;
		pose.leftHand = pose.rightHand = MakeVector3(0, 0, 0);
		pose.aimSmooth = SmoothStep(aimDownState);
		pose.eyeMatrix = Matrix4::FromAxis(-player.GetRight(), player.GetFront(), -player.GetUp(),
		                                   player.GetEye());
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

		lastLeftHand = pose.leftHand;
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
			const Vector3 shoulder = shoulders[i] + swing * (1.f - aimDownState);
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

	Matrix4 ViewWeapon::GetTilt(float amount) const {
		return Turn(MakeVector3(-upwards.position, 0.f, sideways.position) * amount);
	}

#pragma mark - Spade/View.as

	void ViewWeapon::UpdateSpade(Player &p) {
		// 1 at the start of the time until the next stroke, and 0 at its end
		const float bashLeft = p.GetTimeToNextSpade() / 0.2f, digLeft = p.GetTimeToNextDig();
		bash.desired = dig.desired = digAside.desired = 0.f;
		if (bashLeft > 0.f) {
			bash.desired = SmoothStep(std::min(bashLeft, 1.f));
			// it has just hit something, which a spring would take too long to show
			if (bashLeft > lastBash)
				bash.Stop(bash.desired);
		} else if (p.GetWeaponInput().secondary) {
			const float t = Clamp01(digLeft);
			if (t < 0.15f) {
				const float per = t / 0.15f;
				dig.desired = 0.5f * per;
				digAside.desired = 0.45f * per;
			} else if (t < 0.3f) {
				dig.desired = 0.5f;
				digAside.desired = 0.45f;
			} else if (t < 0.5f) {
				float per = (t - 0.3f) / 0.2f;
				per *= per;
				dig.desired = Mix(0.5f, 0.6f, per);
				digAside.desired = Mix(0.45f, -0.1f, per);
			} else {
				const float per = Way(t, 0.5f, 1.f);
				dig.desired = Mix(0.6f, 0.f, per);
				digAside.desired = Mix(-0.1f, 0.f, per);
			}
		}
		lastBash = std::max(bashLeft, 0.f);
	}

	void ViewWeapon::DrawSpade(Pose &pose) {
		Matrix4 mat = Matrix4::Scale(0.033f);

		const float down = lowered.position;
		const float per = sprint.position + down - sprint.position * down;
		mat = Rotate(0.f, 1.f, 0.f, per * 1.3f) * mat;
		mat = Translate(MakeVector3(0.3f, -0.4f, -0.1f) * per) * mat;
		mat = Translate(0.f, down * -0.3f, 0.f) * mat;

		const float hit = bash.position;
		mat = Rotate(1.f, 0.f, 0.f, hit * 1.7f) * mat;
		mat = Translate(hit * 0.2f, hit * 0.3f, 0.f) * mat;

		const float f = dig.position, f2 = digAside.position;
		mat = Translate(f2, f * -0.2f, f2 * -0.25f) * mat;
		mat = Rotate(1.f, 0.f, 0.f, f / 0.32f) * mat;
		mat = Rotate(0.f, 1.f, 0.f, -f) * mat;

		mat = Translate(MakeVector3(-0.3f, 0.7f, 0.3f) + swing) * mat;
		mat = mat * GetTilt();

		pose.leftHand = Apply(mat, 0.f, 0.f, 7.f);
		pose.rightHand = Apply(mat, 0.f, 0.f, -2.f);

		pose.renderer->Add(models->spade, pose.eyeMatrix * mat);
	}

#pragma mark - Block/View.as

	void ViewWeapon::DrawBlock(Pose &pose) {
		Player &p = *pose.player;
		if (p.GetNumBlocks() == 0) {
			pose.leftHand = MakeVector3(0.5f, 0.5f, 0.6f);
			pose.rightHand = MakeVector3(-0.5f, 0.5f, 0.6f);
			return;
		}

		Matrix4 mat = Matrix4::Scale(0.033f);
		mat = Rotate(0.f, 0.f, 1.f, sprint.position * -0.3f) * mat;
		mat = Translate(MakeVector3(0.1f, -0.4f, -0.05f) * sprint.position) * mat;
		mat = Translate(MakeVector3(-0.1f, -0.3f, 0.2f) * lowered.position) * mat;

		// somebody has just placed one, and there is a rebound
		const float wait = p.GetTool() == Player::ToolBlock ? Clamp01(p.GetTimeToNextBlock() * 2.f) : 0.f;
		mat = Rotate(1.f, 0.f, 0.f, wait * 0.8f) * mat;
		mat = Translate(MakeVector3(0.f, 0.1f, 0.2f) * wait) * mat;
		const float back = place.position * 5.f;
		mat = Rotate(1.f, 0.f, 0.f, back * 0.25f) * mat;
		mat = Translate(MakeVector3(0.f, 0.05f, 0.1f) * back) * mat;

		mat = Translate(MakeVector3(-0.3f, 0.7f, 0.3f) + swing) * mat;
		mat = mat * GetTilt();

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

		if (readyState <= 0.9999f) {
			// throwing
			const float per = std::min(readyState * 3.f, 1.f);
			// the left hand leaves the picture
			pose.leftHand = Mix(lastLeftHand, MakeVector3(0.5f, 0.5f, 0.6f), std::max(per, 0.f));
			float p2 = per - 0.6f;
			p2 = 0.9f - p2 * p2 * 2.5f;
			pose.rightHand = MakeVector3(-0.2f, p2, -0.9f + per * 1.8f);
			return;
		}

		Matrix4 mat = Matrix4::Scale(0.033f);
		mat = Turn(MakeVector3(-0.3f, -0.1f, -0.2f) * sprint.position) * mat;
		mat = Translate(MakeVector3(0.1f, -0.2f, 0.05f) * sprint.position) * mat;
		mat = Turn(MakeVector3(-0.5f, -0.2f, 0.f) * lowered.position) * mat;
		mat = Translate(MakeVector3(0.3f, -0.5f, 0.1f) * lowered.position) * mat;

		float bring = 1.f - std::min((readyState - 1.f) * 2.f, 1.f);
		bring = 1.f - bring * bring;
		float pin = 0.f, side = 0.f;
		if (cookTime > 0.0001f) {
			pin = std::min(cookTime * 8.f, 2.f);
			if (pin > 1.f) {
				side = pin - 1.f;
				bring -= side * 2.f;
			}
		}

		mat = Translate(MakeVector3(-0.3f, 0.7f, 0.2f) + swing) * mat;
		Matrix4 left = mat, grenade = mat;
		if (bring < 1.f) {
			const float per = 1.f - bring;
			left = Translate(side * 0.5f, per * 0.1f, per * 0.1f) * mat;
			grenade = Translate(side * -0.5f, per * -0.2f, 0.f) * mat;
		}
		grenade = grenade * GetTilt();

		// the left hand goes to the pin, and then out of the way
		const Vector3 atPin = Apply(left, 2.5f, -0.2f, 0.f);
		pose.leftHand = pin < 1.f ? Mix(Apply(left, 10.f, 0.f, 8.f), atPin, pin)
		                          : Mix(atPin, Apply(left, -0.3f, 0.f, 4.f), pin - 1.f);
		pose.rightHand = Apply(grenade, -2.f, -1.f, 1.f);

		pose.renderer->Add(models->grenade, pose.eyeMatrix * grenade);
	}

#pragma mark - BasicViewWeapon.as

	const ViewWeapon::Gun &ViewWeapon::GetGun(WeaponType type) {
		static const Gun rifle = {MakeVector3(0.f, 16.f, -4.6f), 0.35f, 0.5f, 0.3f},
		                 smg = {MakeVector3(0.f, 5.f, -4.9f), 0.5f, 0.25f, 0.2f},
		                 shotgun = {MakeVector3(0.f, 8.5f, -4.4f), 0.4f, 0.8f, 0.3f};
		return type == SMG_WEAPON ? smg : type == SHOTGUN_WEAPON ? shotgun : rifle;
	}

	/** How much of a reload is done. It goes on after 1, and is much more if there is none. */
	float ViewWeapon::GetReload(Weapon &gun) {
		const float reload = gun.GetReloadProgress();
		return gun.IsReloading() || reload >= 1.f ? reload : 100.f; // or it was cancelled
	}

	void ViewWeapon::UpdateGun(float dt, Weapon &gun) {
		const float reload = GetReload(gun);
		if (reload < lastReload)
			lastReload = -1.f; // another one has begun
		const auto passed = [&](float moment) {
			return lastReload < moment && reload >= moment && reload < 3.f;
		};
		const float wait = gun.TimeToNextFire() / gun.GetDelay();
		if (gun.GetWeaponType() == SHOTGUN_WEAPON) {
			reloadPitch.desired = reloadRoll.desired = reload < 1.2f ? 0.4f : 0.f;
			if (passed(0.4f)) { // a shell
				reloadPitch.velocity = reloadRoll.velocity = 5.f;
				reloadBack.velocity = -1.f;
			}
			// the pump, after a shot, or if the last shell was loaded
			if ((lastWait >= 0.52f && wait < 0.52f && wait > 0.f) ||
			    (passed(1.24f) && gun.GetAmmo() >= gun.GetClipSize())) {
				reloadPitch.velocity = 5.f;
				reloadRoll.velocity = -1.f;
				reloadBack.velocity = 0.5f;
			}
		} else {
			reloadPitch.desired = reload < 0.6f ? 0.6f : 0.f;
			reloadRoll.desired = reload < 0.6f ? 0.6f : reload < 0.9f ? -0.6f : 0.f;
			if (passed(0.1f)) // the hand is on the magazine
				reloadPitch.velocity = 4.f;
			if (passed(0.2f)) // and pulls it out
				reloadPitch.velocity = -4.f;
			if (passed(0.5f)) // the next one is in
				reloadPitch.velocity = 8.f;
			if (passed(0.82f)) { // the handle that loads the first bullet
				reloadPitch.velocity = 5.f;
				reloadBack.velocity = 1.f;
			}
		}
		lastReload = reload;
		lastWait = wait;

		// a gun does not move as much when it is held tight for aiming
		const float aim = SmoothStep(aimDownState);
		const bool smg = gun.GetWeaponType() == SMG_WEAPON;
		recoilUp.strength = smg ? 300.f : 200.f;
		recoilBack.strength = smg ? 300.f : 100.f;
		recoilUp.damping = Mix(16.f, 24.f, aim);
		recoilBack.damping = Mix(smg ? 24.f : 12.f, 20.f, aim);
		recoilTurn.damping = Mix(8.f, 16.f, aim);
		for (Spring *s : {&reloadPitch, &reloadRoll, &reloadBack, &recoilUp, &recoilBack, &recoilTurn})
			s->Update(dt);
	}

	Matrix4 ViewWeapon::GetGunMatrix(const Pose &pose, const Gun &gun) const {
		constexpr float Scale = 0.033f;
		const float hip = 1.f - pose.aimSmooth;

		Matrix4 mat = Turn(MakeVector3(0.3f, -0.1f, -0.55f) * (sprint.position * hip));
		mat = Translate(MakeVector3(0.23f, -0.05f, 0.15f) * (sprint.position * hip)) * mat;

		const float down = lowered.position * hip;
		mat = Turn(MakeVector3(0.f, 0.2f, 0.f) * down) * Turn(MakeVector3(0.f, 0.f, -1.3f) * down) * mat;
		mat = Translate(MakeVector3(0.1f, -0.3f, 0.1f) * down) * mat;

		// recoil
		const float turn = recoilTurn.position * gun.turn;
		mat = Turn(MakeVector3(-recoilUp.position, turn, turn) * hip) * mat;
		mat = mat * Translate(0.f, -Mix(gun.backAiming, gun.back, hip) * recoilBack.position,
		                      -0.1f * recoilUp.position * hip);

		mat = Translate(MakeVector3(-0.13f * hip, 0.5f,
		                            Mix(0.2f, -gun.sight.z * Scale, pose.aimSmooth)) +
		                swing * hip) *
		      mat;
		mat = mat * GetTilt(2.f * hip);
		if (pose.aimSmooth > 0.f)
			mat = AdjustToAlignSight(mat, gun.sight * Scale, pose.aimSmooth);

		// reload
		mat *= Rotate(0.f, 1.f, 0.f, 0.6f * reloadRoll.position * hip);
		mat *= Rotate(-1.f, 0.f, 0.f, 0.25f * reloadPitch.position * hip);
		mat *= Translate(MakeVector3(0.f, -reloadBack.position, -Scale * reloadPitch.position) * hip);
		return mat;
	}

	void ViewWeapon::WeaponFired(Player &player, bool outdoors) {
		const WeaponType type = player.GetWeapon().GetWeaponType();
		recoilUp.velocity += type == SMG_WEAPON ? 0.75f : type == SHOTGUN_WEAPON ? 2.5f : 1.5f;
		recoilBack.position += 0.1f;
		recoilBack.velocity += type == SMG_WEAPON ? 0.f : 1.f;
		recoilTurn.velocity += SampleRandomFloat() * 2.f - 1.f;

		SoundParam loud, soft;
		loud.volume = 8.f;
		soft.volume = 0.7f;
		switch (type) {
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

	namespace {
		/** Where a magazine is while another one is put in, in voxels. */
		Vector3 MagazinePlace(float reload) {
			const float out = Way(reload, 0.2f, 0.25f) - Way(reload, 0.4f, 0.5f);
			return MakeVector3(0.f, 0.f, 15.f * out);
		}
	} // namespace

	void ViewWeapon::DrawRifle(Pose &pose) {
		const float reload = GetReload(pose.player->GetWeapon());
		const Matrix4 held = GetGunMatrix(pose, GetGun(RIFLE_WEAPON));
		const Matrix4 mat = held * Matrix4::Scale(0.033f);
		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		muzzle = Apply(pose.eyeMatrix * held, 0.f, 0.7f, -0.05f);
		eject = Apply(pose.eyeMatrix * held, 0.f, -0.1f, -0.05f);
		pose.renderer->Add(models->rifleBody,
		                   weapMatrix * Matrix4::Scale(0.5f) * Translate(-0.5f, 0.f, 0.f));

		// draw sights
		pose.renderer->Add(models->rifleSight1, weapMatrix * Translate(0.0125f, -8.f, -4.5f) *
		                                          Matrix4::Scale(0.025f)); // rear
		pose.renderer->Add(models->rifleSight2, weapMatrix * Translate(0.025f, 16.f, -4.575f) *
		                                          Matrix4::Scale(0.05f)); // front pin

		const Vector3 magazine = MagazinePlace(reload) + MakeVector3(0.f, 1.f, 1.f);
		pose.renderer->Add(models->rifleMagazine, weapMatrix * Translate(magazine));

		const Vector3 left = MakeVector3(1.f, 6.f, 1.f), atMagazine = magazine + MakeVector3(0.f, 0.f, 4.f);
		pose.leftHand = Apply(mat, reload < 0.6f ? Mix(left, atMagazine, Way(reload, 0.f, 0.1f))
		                                         : Mix(atMagazine, left, Way(reload, 0.6f, 0.7f)));

		// the right hand pulls the handle once
		const Vector3 right = MakeVector3(0.f, -8.f, 2.f) - MakeVector3(0.f, 3.f, 0.5f) * sprint.position;
		const Vector3 handle = MakeVector3(-3.f, -4.f, -5.f) - MakeVector3(0.f, 2.f, -3.f) * sprint.position;
		const Vector3 pulled = handle + MakeVector3(-1.f, -4.f, 0.f);
		pose.rightHand = Apply(mat, reload < 0.82f   ? Mix(right, handle, Way(reload, 0.7f, 0.8f))
		                            : reload < 0.87f ? Mix(handle, pulled, Way(reload, 0.82f, 0.87f))
		                                             : Mix(pulled, right, Way(reload, 0.87f, 1.f)));
	}

#pragma mark - SMG/View.as

	void ViewWeapon::DrawSmg(Pose &pose) {
		const float reload = GetReload(pose.player->GetWeapon());
		const Matrix4 held = GetGunMatrix(pose, GetGun(SMG_WEAPON));
		const Matrix4 mat = held * Matrix4::Scale(0.033f);
		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		muzzle = Apply(pose.eyeMatrix * held, 0.f, 0.35f, -0.05f);
		eject = Apply(pose.eyeMatrix * held, 0.f, -0.1f, -0.05f);
		pose.renderer->Add(models->smgBody, weapMatrix);

		// draw sights
		pose.renderer->Add(models->smgSight1, weapMatrix * Translate(0.05f, 5.f, -4.85f) *
		                                        Matrix4::Scale(0.1f)); // front
		pose.renderer->Add(models->smgSight3, weapMatrix * Translate(0.025f, 5.f, -4.875f) *
		                                        Matrix4::Scale(0.05f)); // front pin
		pose.renderer->Add(models->smgSight2, weapMatrix * Translate(0.04f, -9.f, -4.9f) *
		                                        Matrix4::Scale(0.08f)); // rear

		const Vector3 magazine = MagazinePlace(reload) + MakeVector3(0.f, 3.f, 1.f);
		pose.renderer->Add(models->smgMagazine, weapMatrix * Translate(magazine));

		// the left hand does all the work
		const Vector3 left = MakeVector3(1.f, 3.f, 0.5f), atMagazine = magazine + MakeVector3(0.f, 0.f, 4.f);
		const Vector3 handle = MakeVector3(4.f, 5.f, 0.f), pulled = MakeVector3(4.f, -1.f, 0.f);
		pose.leftHand = Apply(mat, reload < 0.6f    ? Mix(left, atMagazine, Way(reload, 0.f, 0.1f))
		                           : reload < 0.82f ? Mix(atMagazine, handle, Way(reload, 0.6f, 0.8f))
		                           : reload < 0.87f ? Mix(handle, pulled, Way(reload, 0.82f, 0.87f))
		                                            : Mix(pulled, left, Way(reload, 0.87f, 1.f)));
		pose.rightHand =
		  Apply(mat, MakeVector3(0.f, -8.f, 2.f) - MakeVector3(0.f, 3.f, 0.5f) * sprint.position);
	}

#pragma mark - Shotgun/View.as

	void ViewWeapon::DrawShotgun(Pose &pose) {
		Weapon &weapon = pose.player->GetWeapon();
		const float reload = GetReload(weapon), wait = weapon.TimeToNextFire() / weapon.GetDelay();
		const Matrix4 held = GetGunMatrix(pose, GetGun(SHOTGUN_WEAPON));
		const Matrix4 mat = held * Matrix4::Scale(0.033f);
		const Matrix4 weapMatrix = pose.eyeMatrix * mat;
		muzzle = Apply(pose.eyeMatrix * held, 0.f, 0.35f, -0.1f);
		eject = Apply(pose.eyeMatrix * held, -0.025f, -0.1f, -0.1f);
		pose.renderer->Add(models->shotgunBody, weapMatrix);

		// draw sights
		pose.renderer->Add(models->shotgunSight2, weapMatrix * Translate(0.025f, -9.f, -4.4f) *
		                                            Matrix4::Scale(0.05f)); // rear
		pose.renderer->Add(models->shotgunSight1, weapMatrix * Translate(0.025f, 8.5f, -4.4f) *
		                                            Matrix4::Scale(0.05f)); // front pin

		// The pump goes back and forth after a shot, or after the last shell.
		float back = 0.f;
		if (wait > 0.f)
			back = Way(wait, 0.2f, 0.3f) - Way(wait, 0.42f, 0.52f);
		else if (weapon.GetAmmo() >= weapon.GetClipSize())
			back = Way(reload, 1.1f, 1.24f) - Way(reload, 1.52f, 1.72f);
		const Vector3 pump = MakeVector3(0.f, -2.f * back, 0.f);
		pose.renderer->Add(models->shotgunPump, weapMatrix * Translate(pump));

		const Vector3 onPump = pump + MakeVector3(1.f, 4.f, 1.f), load = MakeVector3(1.f, -2.f, 1.f);
		const float away = wait > 0.f ? 0.f : Way(reload, 0.f, 0.4f) - Way(reload, 0.72f, 1.f);
		const Vector3 hand = Mix(onPump, load, away);
		pose.leftHand = Apply(mat, hand);
		if (wait <= 0.f && reload > 0.1f && reload < 0.62f) {
			// The hand brings a shell and puts it into the gun. ZeroSpades does not show one.
			const float inside = Way(reload, 0.4f, 0.62f);
			const Vector3 shell =
			  hand + MakeVector3(1.8f - 2.5f * inside, 2.5f + 3.f * inside, -1.8f);
			pose.renderer->Add(models->shotgunShell,
			                   weapMatrix * Translate(shell) * Matrix4::Scale(0.45f));
		}
		pose.rightHand =
		  Apply(mat, MakeVector3(0.f, -8.f, 2.f) - MakeVector3(0.f, 3.f, 0.5f) * sprint.position);
	}
} // namespace ps2
