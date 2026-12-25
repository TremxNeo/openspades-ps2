// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <memory>

#include <Client/Player.h>
#include <Client/Weapon.h>
#include <Client/World.h>
#include <Core/Math.h>

#include "assets.h"
#include "audio.h"
#include "model.h"

namespace ps2 {
	/**
	 * The tool in the player's hands: `client::ClientPlayer`'s first person half and
	 * the view skins in `Resources/Scripts/Skin`, which are AngelScript there. It moves as
	 * in ZeroSpades, whose README credits PTrooper with these animations.
	 */
	class ViewWeapon {
	public:
		ViewWeapon(const Assets &assets, Audio &audio);
		~ViewWeapon();

		/** After a respawn: forget the old player's pose. */
		void Reset(spades::client::Player &player);
		void Update(float dt, spades::client::Player &player);

		void WeaponFired(spades::client::Player &player, bool outdoors);
		void ReloadingWeapon(spades::client::Player &player);
		void ReloadedWeapon(spades::client::Player &player);

		bool IsChangingTool(spades::client::Player &player) const {
			return currentTool != player.GetTool() || toolRaiseState < .999f;
		}
		float GetSprintState() const { return sprintState; }
		float GetAimDownState() const { return aimDownState; }
		/** How much aiming magnifies the view. */
		float GetZoom(spades::client::Player &player) const;

		void Draw(ModelRenderer &renderer, spades::client::Player &player);
		/** World position of the muzzle, as of the last `Draw`. */
		spades::Vector3 GetMuzzlePosition() const { return muzzle; }
		/** The same for where empty shells come out. */
		spades::Vector3 GetEjectPosition() const { return eject; }

	private:
		/** `ViewWeaponSpring` in BasicViewWeapon.as. */
		struct Spring {
			float strength, damping;
			float position = 0.f, desired = 0.f, velocity = 0.f;

			Spring(float strength, float damping) : strength(strength), damping(damping) {}
			void Update(float dt);
			void Stop(float at = 0.f) {
				position = desired = at;
				velocity = 0.f;
			}
		};
		/** What makes the guns different. */
		struct Gun {
			/** Where one looks through when aiming, in voxels. */
			spades::Vector3 sight;
			/** How far a shot pushes it back, when aiming and otherwise, and how much it turns. */
			float backAiming, back, turn;
		};
		struct Models;
		std::unique_ptr<Models> models;
		Audio &audio;

		spades::client::Player::ToolType currentTool = spades::client::Player::ToolSpade;
		float sprintState = 0.f, aimDownState = 0.f, toolRaiseState = 0.f;
		/** The last values, to see which way they go. */
		float lastSprint = 0.f, lastRaised = 0.f;
		spades::Vector3 viewWeaponOffset, lastFront, muzzle, eject;
		/** `viewWeaponOffset`, with the steps and the breath. */
		spades::Vector3 swing;

		// for all tools
		Spring sprint{100.f, 10.f}, lowered{200.f, 20.f}, sideways{100.f, 12.f}, upwards{100.f, 12.f};
		// for guns
		Spring reloadPitch{150.f, 12.f}, reloadRoll{150.f, 16.f}, reloadBack{150.f, 12.f};
		Spring recoilUp{200.f, 24.f}, recoilBack{100.f, 16.f}, recoilTurn{50.f, 8.f};
		/** How far the reload was in the last frame. */
		float lastReload = 100.f;
		/** The same for `Weapon::TimeToNextFire`, as a part of the time between shots. */
		float lastWait = 0.f;
		// for the other tools
		Spring bash{600.f, 26.f}, dig{600.f, 26.f}, digAside{600.f, 26.f}, place{150.f, 12.f};
		float lastBash = 0.f, lastPlace = 0.f;
		spades::Vector3 lastLeftHand;

		// inputs and results of one frame's pose
		struct Pose {
			spades::client::Player *player;
			float aimSmooth;
			spades::Matrix4 eyeMatrix;
			ModelRenderer *renderer;
			spades::Vector3 leftHand, rightHand;
		};

		static float GetReload(spades::client::Weapon &gun);
		static const Gun &GetGun(WeaponType);
		void StopSprings();
		void UpdateSwing(float dt, spades::client::Player &player);
		void UpdateGun(float dt, spades::client::Weapon &gun);
		void UpdateSpade(spades::client::Player &player);

		/** Tilts what is held when its owner moves. */
		spades::Matrix4 GetTilt(float amount = 2.f) const;
		spades::Matrix4 GetGunMatrix(const Pose &pose, const Gun &gun) const;
		void DrawSpade(Pose &pose);
		void DrawBlock(Pose &pose);
		void DrawGrenade(Pose &pose);
		void DrawRifle(Pose &pose);
		void DrawSmg(Pose &pose);
		void DrawShotgun(Pose &pose);
		void DrawArms(const Pose &pose);
	};
} // namespace ps2
