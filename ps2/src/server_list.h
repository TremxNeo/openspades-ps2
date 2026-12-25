// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <string>
#include <vector>

#include "gfx.h"
#include "network.h"
#include "ui.h"

namespace ps2 {
	struct ServerEntry {
		std::string name, address, map, mode, version;
		int ping, players, maxPlayers;
	};
	/** Reads what the master server sends: `gui::MainScreenHelper::ServerListQuery`. */
	std::vector<ServerEntry> ParseServerList(const std::string &json);

	/** The list of servers in the main menu. */
	class ServerList {
	public:
		enum class Result { None, Join, TypeAddress, Close };

		explicit ServerList(Network &network) : network(network) {}

		/** Gets the list again. */
		void Refresh() {
			network.Cancel();
			network.Retry();
			state = State::Waiting;
		}
		/** Finds a server that was typed in, and joins it. */
		void Find(const std::string &address, const std::string &version);

		Result Update(const MenuInput::Buttons &buttons);
		void Draw(Gfx &gfx, bool wide) const;

		/** The one to join. */
		const ServerEntry &GetChosen() const { return chosen; }

	private:
		enum class State {
			/** Until the network is ready. */
			Waiting,
			Fetching,
			Ready,
			Failed,
			/** Asks for the address of a typed name. */
			WaitingToFind,
			Finding,
			NotFound
		};
		enum class Order { Players, Ping, Name, Count };

		Network &network;
		State state = State::Waiting;
		Order order = Order::Players;
		std::vector<ServerEntry> servers;
		int selected = 0, first = 0;
		ServerEntry chosen;

		void Sort();
		void DrawHelp(Gfx &gfx) const;
		void KeepInView();
		std::string DescribeState() const;
	};
} // namespace ps2
