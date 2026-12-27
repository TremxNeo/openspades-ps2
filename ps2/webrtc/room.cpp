// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "room.h"

#include <algorithm>
#include <cctype>

#include <ngnet/host.h>
#include <ngnet/p2p.h>
#include <ngnet/transport.h>

#include "../src/language.h"
#include "system.h"

namespace {
	constexpr const char *Prefix = "room:";
	/**
	 * Fewer than Atyha's own, which are where a game announces itself: each of them costs the
	 * console's processor a good part of a second. One that answers is enough.
	 */
	constexpr const char *Relays =
	  "wss://nos.lol wss://relay.primal.net wss://relay.nostr.net wss://relay.snort.social";
	/** For the last connection to come to its end. */
	constexpr int Patience = 5000;

	std::string code, password;
	ENetPeer room = {};
	enet_uint32 greeting = 0;
	bool started = false, failed = false;
	uint64_t askedAt = 0;

	void Start() {
		ngnet_endpoint_t to = {};
		to.join_code = code.c_str();
		to.password = password.c_str();
		to.relays = Relays;
		const int result = transport_connect_endpoint(&to, 2, greeting);
		started = result > 0;
		failed = result < 0 || (!started && webrtc_now() - askedAt > Patience);
	}
} // namespace

namespace ps2 {
	std::string ReadRoomCode(const std::string &text) {
		const std::size_t blank = std::min(text.find(' '), text.size());
		const std::string first = text.substr(0, blank);
		char out[16];
		// a server's address can be one long number
		if (std::all_of(first.begin(), first.end(), [](unsigned char c) { return std::isdigit(c); }) ||
		    !p2p_code_norm(first.c_str(), out, sizeof(out)))
			return std::string();
		return std::string(Prefix) + out + text.substr(blank);
	}

	bool IsRoom(const std::string &address) { return address.compare(0, 5, Prefix) == 0; }

	ENetAddress ChooseRoom(const std::string &address) {
		const std::size_t blank = std::min(address.find(' '), address.size());
		code = address.substr(5, blank - 5);
		password = blank < address.size() ? address.substr(blank + 1) : std::string();
		// no server can be there
		ENetAddress nowhere = {};
		return nowhere;
	}

	std::string GetRoomProblem() {
		const std::string text = code.empty() ? "" : transport_error();
		return text.empty() ? text : Tr(text);
	}
} // namespace ps2

ENetPeer *room_host_connect(ENetHost *host, const ENetAddress *address, size_t numChannels,
                            enet_uint32 data) {
	if (address->host || address->port) {
		code.clear();
		return enet_host_connect(host, address, numChannels, data);
	}
	ngnet_set_log([](int, const char *) {});
	room = ENetPeer();
	room.host = host;
	greeting = data;
	askedAt = webrtc_now();
	Start();
	return &room;
}

int room_host_service(ENetHost *host, ENetEvent *event, enet_uint32 timeout) {
	if (room.host != host)
		return enet_host_service(host, event, timeout);
	// ENet does its work even if nobody wants to know. This does it by itself.
	if (!event)
		return 0;
	*event = ENetEvent();
	event->peer = &room;
	if (!started && !failed)
		Start();
	if (failed) {
		failed = false;
		started = true;
		event->type = ENET_EVENT_TYPE_DISCONNECT;
		return 1;
	}
	transport_event in;
	if (!started || transport_service(&in, static_cast<int>(timeout)) <= 0)
		return 0;
	switch (in.type) {
		case TRANSPORT_EVENT_CONNECT: event->type = ENET_EVENT_TYPE_CONNECT; break;
		case TRANSPORT_EVENT_RECEIVE:
			event->type = ENET_EVENT_TYPE_RECEIVE;
			event->packet = enet_packet_create(in.data, in.length, ENET_PACKET_FLAG_RELIABLE);
			host->totalReceivedData += static_cast<enet_uint32>(in.length);
			break;
		default:
			event->type = ENET_EVENT_TYPE_DISCONNECT;
			event->data = in.reason;
			break;
	}
	transport_event_done(&in);
	return 1;
}

int room_peer_send(ENetPeer *peer, enet_uint8 channel, ENetPacket *packet) {
	if (peer != &room)
		return enet_peer_send(peer, channel, packet);
	const bool reliable = packet->flags & ENET_PACKET_FLAG_RELIABLE;
	transport_send(reliable ? 0 : 1, packet->data, packet->dataLength, reliable);
	room.host->totalSentData += static_cast<enet_uint32>(packet->dataLength);
	enet_packet_destroy(packet);
	return 0;
}

void room_peer_disconnect(ENetPeer *peer, enet_uint32 data) {
	if (peer != &room)
		enet_peer_disconnect(peer, data);
	else if (started)
		transport_disconnect(data);
	else
		failed = true;
}

void room_peer_reset(ENetPeer *peer) {
	if (peer != &room) {
		enet_peer_reset(peer);
		return;
	}
	transport_reset();
	room.host = nullptr;
}
