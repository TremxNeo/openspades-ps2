// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <set>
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

		/** The list for the memory card, at most `MostText` bytes, and back from there. */
		std::string Write() const;
		void Read(const std::string &text);
		static constexpr int MostText = 16000;
		/**
		 * Whether the list on the card is out of date: `always` if there is any difference,
		 * or only if it is worth a moment's wait.
		 */
		bool IsWorthKeeping(bool always) const;
		/** It has been written, or there is no card. */
		void Kept() { kept = GetAddresses(); }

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
			/** One of last time's servers was chosen before the network was ready. */
			WaitingToJoin,
			Finding,
			NotFound
		};
		enum class Order { Players, Ping, Name, Count };

		Network &network;
		State state = State::Waiting;
		Order order = Order::Players;
		std::vector<ServerEntry> servers;
		/** They are from the memory card. Nobody knows who plays there now. */
		bool remembered = false;
		/** The addresses of those on the card. */
		std::set<std::string> kept;
		/** Seconds since there is something wrong with the network. */
		float troubled = 0.f;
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

		std::set<std::string> GetAddresses() const;
		void Sort();
		void FetchNext();
		/** Adds what is not there yet. */
		void Merge(std::vector<ServerEntry> list);
		void DrawHelp(Gfx &gfx) const;
		void KeepInView();
		std::string DescribeState() const;
	};
} // namespace ps2
