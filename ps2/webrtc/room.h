// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Games that a friend hosts, found by a code instead of an address.
#pragma once

#include <string>

#include <enet/enet.h>

namespace ps2 {
	/**
	 * Reads what somebody has typed: a code like "HK4M-7TRW", and after a blank the password
	 * if there is one. Returns an address for `spades::ServerAddress`, or nothing if this is
	 * no code.
	 */
	std::string ReadRoomCode(const std::string &text);
	bool IsRoom(const std::string &address);
	/** The next `room_host_connect` goes there. */
	ENetAddress ChooseRoom(const std::string &address);
	/** For people, in their language: why there is no connection to the room. Can be empty. */
	std::string GetRoomProblem();
} // namespace ps2

// What `NetClient` uses of ENet. With an address from `ChooseRoom` these go through WebRTC, and
// everything else is passed on.
ENetPeer *room_host_connect(ENetHost *, const ENetAddress *, size_t numChannels, enet_uint32 data);
int room_host_service(ENetHost *, ENetEvent *, enet_uint32 timeout);
int room_peer_send(ENetPeer *, enet_uint8 channel, ENetPacket *);
void room_peer_disconnect(ENetPeer *, enet_uint32 data);
void room_peer_reset(ENetPeer *);
