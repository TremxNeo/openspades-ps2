// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <memory>

#include <Client/Player.h>
#include <Client/World.h>
#include <Core/Math.h>

#include "assets.h"
#include "audio.h"
#include "model.h"

namespace ps2 {
	/**
	 * The tool in the player's hands: `client::ClientPlayer`'s first person half and
	 * the view skins in `Resources/Scripts/Skin`, which are AngelScript there.
	 */
	class ViewWeapon {
	public:
		ViewWeapon(const Assets &assets, Audio &audio);
		~ViewWeapon();

		/** After a respawn: forget the old player's pose. */
		void Reset(spades::client::Player &player);
		void Update(float dt, spades::client::Player &player);
		/** The player got another gun: bring it up from below. */
		void RaiseAgain() { toolRaiseState = 0.f; }

		void WeaponFired(spades::client::Player &player, bool outdoors);
		void HitWithSpade();
		void ReloadingWeapon(spades::client::Player &player);
		void ReloadedWeapon(spades::client::Player &player);

		bool IsChangingTool(spades::client::Player &player) const {
			return currentTool != player.GetTool() || toolRaiseState < .999f;
		}
		float GetSprintState() const { return sprintState; }
		float GetAimDownState() const { return aimDownState; }
		/** How much aiming magnifies the view. */
		float GetZoom(spades::client::Player &player) const;

		void Draw(ModelRenderer &renderer, spades::client::Player &player, float worldTime);
		/** World position of the muzzle, as of the last `Draw`. */
		spades::Vector3 GetMuzzlePosition() const { return muzzle; }

	private:
		struct Models;
		std::unique_ptr<Models> models;
		Audio &audio;

		spades::client::Player::ToolType currentTool = spades::client::Player::ToolSpade;
		float sprintState = 0.f, aimDownState = 0.f, toolRaiseState = 0.f;
		float sprintStateSmooth = 0.f;
		float localFireVibration = 0.f;
		spades::Vector3 viewWeaponOffset, lastFront, muzzle;

		// inputs and results of one frame's pose
		struct Pose {
			spades::client::Player *player;
			float raiseState, aimSmooth;
			spades::Vector3 swing;
			spades::Matrix4 eyeMatrix;
			ModelRenderer *renderer;
			spades::Vector3 leftHand, rightHand;
		};

		spades::Matrix4 GetWeaponMatrix(const Pose &pose, float zPos) const;
		void DrawSpade(Pose &pose);
		void DrawBlock(Pose &pose);
		void DrawGrenade(Pose &pose);
		void DrawRifle(Pose &pose);
		void DrawSmg(Pose &pose);
		void DrawShotgun(Pose &pose);
		void DrawArms(const Pose &pose);
	};
} // namespace ps2
