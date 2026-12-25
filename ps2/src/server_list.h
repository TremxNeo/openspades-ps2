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
			state = State::Waiting;
			failures = 0;
			problems.clear();
		}
		/** Finds a server that was typed in, and joins it. */
		void Find(const std::string &address, const std::string &version);

		Result Update(float dt, const MenuInput::Buttons &buttons);
		void Draw(Gfx &gfx, bool wide) const;

		/** The one to join. */
		const ServerEntry &GetChosen() const { return chosen; }
		const std::vector<ServerEntry> &GetServers() const { return servers; }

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
		/** The lists come from several places, one after the other. This is the current one. */
		int source = 0;
		/** How many of them have sent something since the last `Waiting`. */
		int arrived = 0;
		/** What went wrong with each of them, or with the address that was typed in. */
		std::vector<std::string> problems;
		/** How often in a row the list did not arrive, and seconds until the next try. */
		int failures = 0;
		float retry = 0.f;

		void Sort();
		void FetchNext();
		/** Adds what is not there yet. */
		void Merge(std::vector<ServerEntry> list);
		void DrawHelp(Gfx &gfx) const;
		void KeepInView();
		std::string DescribeState() const;
	};
} // namespace ps2
