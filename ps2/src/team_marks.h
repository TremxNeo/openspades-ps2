// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Based on how ZeroSpades draws its `Teamplay`, Copyright (c) 2026 Fran6nd and others.
#pragma once

#include <string>
#include <vector>

#include <Client/Teamplay.h>
#include <Client/World.h>

#include "bodies.h"
#include "camera.h"
#include "gfx.h"
#include "hud.h"

namespace ps2 {
	/**
	 * What a server with the Teamplay extension lets one see: a compass, where the others of
	 * one's team are, places that somebody points at, and players that it reveals through
	 * walls.
	 */
	class TeamMarks {
	public:
		/** What the server has said, which is empty without that extension. */
		spades::client::Teamplay state;

		/** Whose eyes these are, and what of all this they see. */
		struct Viewer {
			spades::client::World &world;
			/** Null before joining a team. */
			spades::client::Player *player;
			/** The camera, and from where the compass measures. */
			const Camera &cam;
			spades::Vector3 position;
			/** Whether the player wants to see their team. */
			bool showTeam;
			/** One of `Settings::NameTags`. */
			int nameTags;
			/** How far a gun is at the eye, 0 to 1. */
			float aimDownState;
			bool wide;
		};

		void Update(float dt);

		/** The outlines of players, in front of everything in the world. */
		void DrawBodies(Gfx &gfx, const Viewer &viewer, const Bodies &bodies,
		                const Atmosphere &atmosphere) const;
		/** All else in the picture. */
		void Draw(Gfx &gfx, const Viewer &viewer) const;
		void AddTo(std::vector<MapMark> &marks, const Viewer &viewer) const;

		/** Where the compass is. */
		static constexpr float CompassTop = 22.f, CompassHeight = 18.f;

	private:
		float time = 0.f;

		/** Whether this one shows because the server allows one to see one's team. */
		bool IsInTeam(const Viewer &viewer, spades::client::Player &player) const;
		/** The player whom a mark is about, or null if there is nobody to see. */
		spades::client::Player *FindMarked(const Viewer &viewer,
		                                   const spades::client::Teamplay::Mark &mark) const;
		/** Marks of one's own team change between two colours. */
		spades::IntVector3 GetColor(const Viewer &viewer, spades::client::Player &player,
		                            const spades::client::Teamplay::Mark &mark) const;

		/** An arrow above somebody's head, with what there is to say about them. */
		void DrawArrow(Gfx &gfx, const Viewer &viewer, spades::client::Player &player,
		               spades::IntVector3 color, bool alwaysNamed, const std::string *reason,
		               bool named) const;
		void DrawPing(Gfx &gfx, const Viewer &viewer,
		              const spades::client::Teamplay::Ping &ping) const;
		void DrawCompass(Gfx &gfx, const Viewer &viewer) const;
	};
} // namespace ps2
