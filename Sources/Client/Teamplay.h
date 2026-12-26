/*
 Copyright (c) 2026 Fran6nd, ZeroSpades developers.

 This file is part of ZeroSpades, a fork of OpenSpades.

 ZeroSpades is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 ZeroSpades is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with ZeroSpades.  If not, see <http://www.gnu.org/licenses/>.

 */

// Shortened for the PS2, whose floating point unit knows neither NaN nor infinity.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <Core/Math.h>

namespace spades {
	namespace client {

		/**
		 * What the *Teamplay* protocol extension (extension id 48, packet id 112) makes the
		 * client remember: what the server permits and where north is, the pings that are on
		 * screen, and the players that the server reveals through walls.
		 *
		 * The protocol makes expiry the client's job, so both end here.
		 */
		class Teamplay {
		public:
			/** Permissions for things that the client would do by itself. None of them says
			 * anything about a ping or a mark, which is drawn where its packet says. */
			enum Feature : std::uint8_t {
				/** The client may show its own teammates through walls. */
				FeatureTeamESP = 1 << 0,
				/** The client may send pings. */
				FeaturePing = 1 << 1,
				/** The client may draw a compass. */
				FeatureCompassHud = 1 << 2,
			};

			/** Where to show a ping or a mark. */
			enum Surface : std::uint8_t {
				/** In the world: a marker, or the outline of the player's body. */
				SurfaceWorld = 1 << 0,
				SurfaceMinimap = 1 << 1,
				/** Only if the server allows a compass. */
				SurfaceCompass = 1 << 2,
			};

			enum MarkFlag : std::uint8_t {
				/** The mark ends the next time the marked player spawns. */
				MarkFlagClearOnRespawn = 1 << 0,
				/** The client shows the marked player's name. Without this, it must not. */
				MarkFlagShowName = 1 << 1,
			};

			/** Stands for the server where otherwise a player's number is. */
			static constexpr int ServerId = 255;

			/** How long a packet says that something lasts, in seconds. */
			struct Duration {
				/** 0 takes away what is there. */
				float seconds = 0.F;
				/** Until the server takes it away. */
				bool endless = false;
				/** Neither negative nor NaN. */
				bool valid = false;

				Duration() = default;
				explicit Duration(float fromPacket);
				bool Removes() const { return !endless && seconds == 0.F; }
			};

			/** Whether it is a number, and somewhere in the map or a map's height above. */
			static bool IsValidPosition(const Vector3 &position);

			struct Ping {
				/** Who pinged, or `ServerId`. */
				int playerId;
				Vector3 position;
				Duration left;
				std::uint8_t surfaces;
				/** 0 to 255 for each part, as the server wants it. */
				IntVector3 color;
				std::string reason;
				/** Seconds since it was placed. */
				float age = 0.F;

				/** Pings fade during their last moments. */
				float GetOpacity() const;
			};

			struct Mark {
				/** Whom it reveals. */
				int playerId;
				Duration left;
				std::uint8_t surfaces, flags;
				IntVector3 color;
				std::string reason;
			};

			void ApplyConfig(std::uint8_t features, float northX, float northY);
			bool CanShowTeam() const { return (features & FeatureTeamESP) != 0; }
			bool CanSendPing() const { return (features & FeaturePing) != 0; }
			bool CanShowCompass() const { return (features & FeatureCompassHud) != 0; }

			/** Degrees clockwise from north, from 0 to less than 360. */
			float GetBearing(float x, float y) const;

			/** There is one for each player, so this replaces an earlier one or removes it. */
			void SetPing(Ping);
			void SetMark(Mark);
			const std::vector<Ping> &GetPings() const { return pings; }
			const std::vector<Mark> &GetMarks() const { return marks; }
			/** Null if this player has none. */
			const Mark *FindMark(int playerId) const;

			void PlayerSpawned(int playerId);
			void PlayerLeft(int playerId);
			void Update(float dt);
			/** For another map. What the server permits stays. */
			void ClearPlaces();

			/** Makes what somebody wrote safe to draw and to send: one line of UTF-8, at most
			 * `MaxReasonBytes` long. It can be empty. */
			static std::string SanitizeReason(const std::string &reason);
			static constexpr std::size_t MaxReasonBytes = 64;

		private:
			std::uint8_t features = 0;
			float northX = 0.F, northY = -1.F;
			std::vector<Ping> pings;
			std::vector<Mark> marks;
		};

	} // namespace client
} // namespace spades
