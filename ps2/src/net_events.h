// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Stands in for `Client/Client.h`: what `NetClient` needs from it.
#pragma once

#include <string>

#include <Client/World.h>
#include <Core/Math.h>
#include <Core/TMPUtils.h>

namespace spades {
	namespace client {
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
