/*
 Copyright (c) 2013 yvt
 based on code of pysnip (c) Mathias Kaerlev 2011-2012.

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

#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "PhysicsConstants.h"
#include "Player.h"
#include <Core/Debug.h>
#include <Core/Math.h>
#include <Core/ServerAddress.h>
#include <Core/Stopwatch.h>
#include <Core/VersionInfo.h>
#include <OpenSpades.h>

struct _ENetHost;
struct _ENetPeer;
typedef _ENetHost ENetHost;
typedef _ENetPeer ENetPeer;

namespace spades {
	namespace client {
		class Client;
		class Player;
		enum NetClientStatus {
			NetClientStatusNotConnected = 0,
			NetClientStatusConnecting,
			NetClientStatusReceivingMap,
			NetClientStatusConnected
		};

		enum NetExtensionType {
			ExtensionTypeDamageMarkers = 32,
			ExtensionTypeTeamplay = 48,
			ExtensionTypePieMenu = 49,
			ExtensionTypeFlashlight = 50,
			ExtensionTypeDaytimeWeather = 51,
			ExtensionType128Player = 192,
			ExtensionTypeMessageTypes = 193,
			ExtensionTypeKickReason = 194,
			ExtensionTypeNGMap = 195, // a map may come as an ngmap (`GameMapLoader`)
		};

		class World;
		class NetPacketReader;
		struct PlayerInput;
		struct WeaponInput;
		class Grenade;
		struct GameProperties;
		class GameMapLoader;

		class NetClient {
			Client *client;
			NetClientStatus status;
			ENetHost *host;
			ENetPeer *peer;
			std::string statusString;

			class MapDownloadMonitor {
				Stopwatch sw;
				unsigned int numBytesDownloaded;
				GameMapLoader &mapLoader;
				bool receivedFirstByte;

			public:
				MapDownloadMonitor(GameMapLoader &);

				void AccumulateBytes(unsigned int);
				std::string GetDisplayedText();
			};

			/** Only valid in the `NetClientStatusReceivingMap` state */
			std::unique_ptr<GameMapLoader> mapLoader;
			/** Only valid in the `NetClientStatusReceivingMap` state */
			std::unique_ptr<MapDownloadMonitor> mapLoadMonitor;

			std::shared_ptr<GameProperties> properties;

			int protocolVersion;
			/** Extensions supported by both client and server (map of extension id → version) */
			std::unordered_map<uint8_t, uint8_t> extensions;
			/** The server has said if it is day or night. */
			bool knowsSky = false;
			/** Extensions implemented in this client (map of extension id → version) */
			std::unordered_map<uint8_t, uint8_t> implementedExtensions{
			  {ExtensionType128Player, 1},
			  {ExtensionTypeMessageTypes, 1},
			  {ExtensionTypeKickReason, 1},
#ifdef OPENSPADES_PS2
			  {ExtensionTypeNGMap, 1},
			  {ExtensionTypeDamageMarkers, 1},
			  {ExtensionTypeTeamplay, 1},
			  {ExtensionTypePieMenu, 1},
			  {ExtensionTypeFlashlight, 1},
			  {ExtensionTypeDaytimeWeather, 1},
#endif
			};

			class BandwidthMonitor {
				ENetHost *host;
				Stopwatch sw;
				double lastDown;
				double lastUp;

			public:
				BandwidthMonitor(ENetHost *);
				double GetDownlinkBps() { return lastDown * 8.; }
				double GetUplinkBps() { return lastUp * 8.; }
				void Update();
			};

			std::unique_ptr<BandwidthMonitor> bandwidthMonitor;

			std::vector<Vector3> savedPlayerPos;
			std::vector<Vector3> savedPlayerFront;
			std::vector<int> savedPlayerTeam;

			std::vector<std::vector<char>> savedPackets;

			int timeToTryMapLoad;
			bool tryMapLoadOnPacketType;

			unsigned int lastPlayerInput;
			unsigned int lastWeaponInput;

			// used for some scripts including Arena by Yourself
			IntVector3 temporaryPlayerBlockColor;

			bool HandleHandshakePackets(NetPacketReader &);
			void HandleExtensionPacket(NetPacketReader &);
			void HandleGamePacket(NetPacketReader &);
			stmp::optional<World &> GetWorld();
			Player &GetPlayer(int);
			stmp::optional<Player &> GetPlayerOrNull(int);
			Player &GetLocalPlayer();
			stmp::optional<Player &> GetLocalPlayerOrNull();

			std::string DisconnectReasonString(uint32_t);

			void MapLoaded();

			void SendVersion();
			void SendVersionEnhanced(const std::set<std::uint8_t> &propertyIds);
			void SendSupportedExtensions();

#ifdef OPENSPADES_PS2
			/** What belongs to the connection comes at any time. Returns false for all else. */
			bool HandleEarlyPacket(NetPacketReader &);
			void HandleTeamplayPacket(NetPacketReader &);
			void HandlePieMenuPacket(NetPacketReader &);
			void HandleFlashlightPacket(NetPacketReader &);
			void HandleDaytimeWeatherPacket(NetPacketReader &);
#endif

			/** What the server said why it ends the connection. */
			std::string kickReason;

			bool HasExtension(uint8_t id) const { return extensions.count(id) != 0; }

		public:
			NetClient(Client *);
			~NetClient();

			NetClientStatus GetStatus() { return status; }

			/** Whether it says how much each hit of the local player has hurt. */
			bool ServerReportsDamage() const { return HasExtension(ExtensionTypeDamageMarkers); }

			/** Whether it is the server that switches flashlights, one's own as well. */
			bool ServerSwitchesFlashlights() const { return HasExtension(ExtensionTypeFlashlight); }

			std::string GetStatusString();

			/**
			 * Gets how much portion of the map has completed loading.
			 * `GetStatus()` must be `NetClientStatusReceivingMap`.
			 *
			 * @return A value in range `[0, 1]`.
			 */
			float GetMapReceivingProgress();

			/**
			 * Return a non-null reference to `GameProperties` for this connection.
			 * Must be the connected state.
			 */
			std::shared_ptr<GameProperties> &GetGameProperties() {
				SPAssert(properties);
				return properties;
			}

			void Connect(const ServerAddress &hostname);
			void Disconnect();

			int GetPing();

			void DoEvents(int timeout = 0);

#ifdef OPENSPADES_PS2
			/**
			 * Answers the server without handling what it sends. For calling now and
			 * then while a map is decoded, which happens on the only thread there is.
			 */
			void KeepAlive();
#endif

			void SendJoin(int team, WeaponType, std::string name, int kills);
			void SendPosition();
			void SendOrientation(Vector3);
			void SendPlayerInput(PlayerInput);
			void SendWeaponInput(WeaponInput);
			void SendBlockAction(IntVector3, BlockActionType);
			void SendBlockLine(IntVector3 v1, IntVector3 v2);
			void SendReload();
#ifdef OPENSPADES_PS2
			/** Whether the server is about to say if it is day or night. */
			bool IsAwaitingSky() const {
				return HasExtension(ExtensionTypeDaytimeWeather) && !knowsSky;
			}
			/** Asks for it, if `ServerSwitchesFlashlights`. */
			void SendFlashlight(bool on);
			/** To be called only if `Teamplay::CanSendPing`. */
			void SendPing(Vector3 position, const std::string &reason);
#endif
			void SendTool();
			void SendGrenade(const Grenade &);
			void SendHeldBlockColor();
			void SendHit(int targetPlayerId, HitType type);
			void SendChat(std::string, bool global);
			void SendWeaponChange(WeaponType);
			void SendTeamChange(int team);
			void SendHandShakeValid(int challenge);

			double GetDownlinkBps() { return bandwidthMonitor->GetDownlinkBps(); }
			double GetUplinkBps() { return bandwidthMonitor->GetUplinkBps(); }
		};
	} // namespace client
} // namespace spades
