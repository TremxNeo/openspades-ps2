// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Stands in for `Client/Client.h`: what `NetClient` needs from it.
#pragma once

#include <cstdint>
#include <string>

#include <Client/PieMenu.h>
#include <Client/Teamplay.h>
#include <Client/World.h>
#include <Core/Math.h>
#include <Core/TMPUtils.h>

namespace spades {
	namespace client {
		/** As the server describes it, in its units. These numbers are the usual flashlight. */
		struct FlashlightBeam {
			/** How many blocks it reaches, and how wide it is, in 256ths of 180 degrees. */
			uint8_t reach = 60, cone = 128;
			uint8_t color[3] = {255, 179, 128};
			/** Which part of the time it is dark, in 512ths. */
			uint8_t flicker = 0;
		};

		class Client {
		public:
			virtual ~Client() {}

			virtual stmp::optional<World &> GetWorld() = 0;
			/** Takes over `world`, which may be null. */
			virtual void SetWorld(World *world) = 0;

			virtual void MarkWorldUpdate() {}
			/** There is a world, but not yet a player. */
			virtual void JoinedGame() = 0;
			virtual void LocalPlayerCreated() = 0;
			virtual void PlayerCreatedBlock(Player &) = 0;
			virtual void PlayerDestroyedBlockWithWeaponOrTool(IntVector3) = 0;
			virtual void PlayerDiggedBlock(IntVector3) = 0;
			virtual void GrenadeDestroyedBlock(IntVector3) = 0;
			virtual void PlayerSentChatMessage(Player &, bool global, const std::string &) = 0;
			virtual void ServerSentMessage(const std::string &) = 0;
			/** By the local player, if `NetClient::ServerReportsDamage`. */
			virtual void PlayerDamaged(Player &, int amount) = 0;
			/** `now` is false if it has been like that for a while. */
			virtual void PlayerSwitchedFlashlight(Player &, bool on, bool now) = 0;
			/** For the player with this number, or for all others if it is 255. */
			virtual void FlashlightChanged(int playerId, const FlashlightBeam &) = 0;
			/** The server has one of its own. It is empty if there shall be none. */
			virtual void PieMenuReceived(PieMenu) = 0;
			/** What the server permits, and where north is. */
			virtual void TeamplayConfigured(uint8_t features, float northX, float northY) = 0;
			virtual void PingReceived(Teamplay::Ping) = 0;
			virtual void MarkReceived(Teamplay::Mark) = 0;
			virtual void NightChanged(bool night) = 0;
			virtual void PlayerCapturedIntel(Player &) = 0;
			virtual void PlayerPickedIntel(Player &) = 0;
			virtual void PlayerDropIntel(Player &) = 0;
			virtual void TeamCapturedTerritory(int teamId, int territoryId) = 0;
			virtual void TeamWon(int teamId) = 0;
			virtual void PlayerJoinedTeam(Player &) = 0;
			virtual void PlayerSpawned(Player &) = 0;
			virtual void PlayerLeaving(Player &) = 0;
		};
	} // namespace client
} // namespace spades
