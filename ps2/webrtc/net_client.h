// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// For NetClient.cpp: servers can also be a friend's room.
#pragma once

#include "room.h"

#define enet_host_connect room_host_connect
#define enet_host_service room_host_service
#define enet_peer_send room_peer_send
#define enet_peer_disconnect room_peer_disconnect
#define enet_peer_reset room_peer_reset
