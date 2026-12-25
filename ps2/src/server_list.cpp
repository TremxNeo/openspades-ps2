// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "server_list.h"

#include <algorithm>
#include <exception>

#include <json/json.h>

namespace ps2 {
	using namespace colors;

	namespace {
		// `cl_serverListUrl`
		constexpr const char *ListHost = "services.buildandshoot.com",
		                     *ListPath = "/serverlist.json";

		constexpr float Left = 24.f, Top = 20.f, Width = ViewW - 48.f, Height = ViewH - 40.f;
		constexpr float RowHeight = 20.f, ListTop = Top + 58.f;
		constexpr int Rows = 15;
		// what the columns end or begin with
		constexpr float NameX = Left + 14.f, PlayersRight = Left + 316.f, MapX = Left + 334.f,
		                ModeX = Left + 450.f, PingRight = Left + Width - 14.f;

		std::string Lower(std::string s) {
			for (char &c : s)
				if (c >= 'A' && c <= 'Z')
					c += 'a' - 'A';
			return s;
		}
	} // namespace

	std::vector<ServerEntry> ParseServerList(const std::string &text) {
		std::vector<ServerEntry> list;
		Json::Reader reader;
		Json::Value root;
		if (!reader.parse(text, root, false) || !root.isArray())
			return list;
		for (Json::Value::iterator it = root.begin(); it != root.end(); ++it) {
			Json::Value &v = *it;
			if (!v.isObject())
				continue;
			// other people's servers are in there, so anything could be
			try {
				ServerEntry s;
				s.name = PlainText(v["name"].asString());
				s.address = v["identifier"].asString();
				s.map = PlainText(v["map"].asString());
				s.mode = PlainText(v["game_mode"].asString());
				s.version = v["game_version"].asString();
				s.ping = v["latency"].asInt();
				s.players = v["players_current"].asInt();
				s.maxPlayers = v["players_max"].asInt();
				if (!s.address.empty())
					list.push_back(s);
			} catch (const std::exception &) {
			}
		}
		return list;
	}

	void ServerList::Sort() {
		std::stable_sort(servers.begin(), servers.end(),
		                 [&](const ServerEntry &a, const ServerEntry &b) {
			                 switch (order) {
				                 case Order::Ping: return a.ping < b.ping;
				                 case Order::Name: return Lower(a.name) < Lower(b.name);
				                 default: return a.players > b.players;
			                 }
		                 });
		selected = first = 0;
	}

	void ServerList::Find(const std::string &address, const std::string &version) {
		network.Cancel();
		chosen = ServerEntry();
		chosen.name = chosen.address = address;
		chosen.version = version;
		state = State::WaitingToFind;
	}

	void ServerList::KeepInView() {
		first = std::max(std::min(first, selected), selected - Rows + 1);
		first = std::max(std::min(first, static_cast<int>(servers.size()) - Rows), 0);
	}

	ServerList::Result ServerList::Update(const MenuInput::Buttons &buttons) {
		const bool ready = network.GetState() == Network::State::Ready;
		if (network.GetState() == Network::State::NoAdapter)
			network.Retry();
		const Network::Job job = network.GetJob();
		const bool over = job == Network::Job::Done || job == Network::Job::Failed;
		switch (state) {
			case State::Waiting:
				if (ready) {
					network.Get(ListHost, ListPath);
					state = State::Fetching;
				}
				break;
			case State::Fetching:
				if (over) {
					servers = ParseServerList(network.TakeResult());
					Sort();
					state = servers.empty() ? State::Failed : State::Ready;
				}
				break;
			case State::WaitingToFind:
				if (ready) {
					// `aos://` and the port are not for the name server
					std::string host = chosen.address;
					if (host.compare(0, 6, "aos://") == 0)
						host.erase(0, 6);
					network.Resolve(host.substr(0, host.find(':')));
					state = State::Finding;
				}
				break;
			case State::Finding:
				if (over) {
					const std::string number = network.TakeResult();
					state = servers.empty() ? State::Waiting : State::Ready;
					if (number.empty()) {
						state = State::NotFound;
						break;
					}
					const std::size_t port = chosen.address.rfind(':');
					const bool given = port != std::string::npos && port + 1 < chosen.address.size() &&
					                   chosen.address[port + 1] != '/';
					chosen.address =
					  "aos://" + number + (given ? chosen.address.substr(port) : ":32887");
					return Result::Join;
				}
				break;
			default: break;
		}

		if (buttons.pressed & ButtonCircle) {
			network.Cancel();
			// what was on its way has to be asked for again
			if (state != State::Ready)
				state = servers.empty() ? State::Waiting : State::Ready;
			return Result::Close;
		}
		if (buttons.pressed & ButtonSquare)
			return Result::TypeAddress;
		if (buttons.pressed & ButtonTriangle)
			Refresh();
		if ((buttons.pressed & ButtonSelect) && !servers.empty()) {
			order = static_cast<Order>((static_cast<int>(order) + 1) %
			                           static_cast<int>(Order::Count));
			Sort();
		}
		const int count = static_cast<int>(servers.size());
		if (count == 0 || state == State::WaitingToFind || state == State::Finding)
			return Result::None;
		if (buttons.repeated & ButtonUp)
			selected = (selected + count - 1) % count;
		if (buttons.repeated & ButtonDown)
			selected = (selected + 1) % count;
		if (buttons.pressed & (ButtonL1 | ButtonLeft))
			selected = std::max(selected - Rows, 0);
		if (buttons.pressed & (ButtonR1 | ButtonRight))
			selected = std::min(selected + Rows, count - 1);
		KeepInView();
		if (buttons.pressed & ButtonCross) {
			chosen = servers[selected];
			return Result::Join;
		}
		return Result::None;
	}

	std::string ServerList::DescribeState() const {
		if (network.GetState() != Network::State::Ready)
			return Network::Describe(network.GetState());
		switch (state) {
			case State::Waiting:
			case State::Fetching: return "Getting the list of servers...";
			case State::Failed: return "The list of servers did not arrive.";
			case State::WaitingToFind:
			case State::Finding: return "Looking for " + chosen.name + "...";
			case State::NotFound: return chosen.name + " was not found.";
			case State::Ready: break;
		}
		int players = 0;
		for (const ServerEntry &s : servers)
			players += s.players;
		return std::to_string(servers.size()) + " servers, " + std::to_string(players) + " players";
	}

	void ServerList::DrawHelp(Gfx &gfx) const {
		std::vector<std::string> lines;
		switch (network.GetState()) {
			case Network::State::NoAdapter:
				switch (network.GetFault()) {
					case Network::Fault::Silent:
						lines = {"The machine itself says that it has no network adapter. Every",
						         "PlayStation 2 answers something, so this is an emulator, and its",
						         "own PS2 network adapter is off or could not start.",
						         "",
						         "ARMSX2: pause button, Features, Network Play, \"Online (Sockets)\"."};
						break;
					case Network::Fault::NoPort:
						lines = {"There is an adapter, but only its hard disk is switched on.",
						         "In an emulator, switch on its PS2 network (Ethernet) too."};
						break;
					case Network::Fault::Driver:
						lines = {"There is an adapter, but the game could not start it.",
						         "Please report the line below."};
						break;
					default:
						lines = {"The game needs the network port of a slim PlayStation 2,",
						         "or the network adapter of an older one."};
						break;
				}
				lines.push_back("");
				lines.push_back("The game keeps looking for the adapter while you are here.");
				lines.push_back("Playing offline works without it.");
				if (!network.GetDetails().empty())
					lines.push_back("(" + network.GetDetails() + ")");
				break;
			case Network::State::NoCable:
				lines = {"Connect the network port to a router, or to a PC that",
				         "shares its internet connection."};
				break;
			case Network::State::NoAddress:
				lines = {"This takes a few seconds. If it does not go on, the router does not",
				         "give out addresses (DHCP). uLaunchELF's network settings on",
				         "a memory card work without that."};
				break;
			case Network::State::Ready:
				if (state == State::Failed)
					lines = {"It comes from services.buildandshoot.com. Triangle tries again.",
					         "Square is for typing the address of a server instead."};
				break;
			default: break;
		}
		float y = Top + Height * 0.5f - lines.size() * RowHeight * 0.5f;
		for (const std::string &line : lines) {
			DrawTextCentered(gfx, ViewW * 0.5f, y, line.c_str(), White);
			y += RowHeight;
		}
	}

	void ServerList::Draw(Gfx &gfx, bool wide) const {
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, ViewW * 0.5f);
		gfx.Rect(Left, Top, Width, Height, Panel);
		DrawText(gfx, NameX, Top + 10.f, "Servers", White);
		DrawTextRight(gfx, PingRight, Top + 10.f, FitText(DescribeState(), 440.f).c_str(),
		              state == State::Failed || state == State::NotFound ? Red : Grey);

		const uint32_t columns[4] = {order == Order::Name ? White : Grey,
		                             order == Order::Players ? White : Grey, Grey,
		                             order == Order::Ping ? White : Grey};
		const float y0 = Top + 35.f;
		DrawText(gfx, NameX, y0, "Name", columns[0]);
		DrawTextRight(gfx, PlayersRight, y0, "Players", columns[1]);
		DrawText(gfx, MapX, y0, "Map", Grey);
		DrawText(gfx, ModeX, y0, "Mode", Grey);
		DrawTextRight(gfx, PingRight, y0, "Ping", columns[3]);

		const int count = static_cast<int>(servers.size());
		if (count == 0)
			DrawHelp(gfx);
		for (int i = first; i < count && i < first + Rows; i++) {
			const ServerEntry &s = servers[i];
			const float y = ListTop + (i - first) * RowHeight;
			if (i == selected)
				gfx.Rect(Left + 6.f, y - 1.f, Width - 12.f, RowHeight, Selected);
			// full and empty ones are less interesting
			const uint32_t color = i == selected                                  ? Yellow
			                       : s.players == 0 || s.players >= s.maxPlayers ? RGBA(96, 96, 96)
			                                                                     : White;
			DrawText(gfx, NameX, y, FitText(s.name, 226.f).c_str(), color);
			DrawTextRight(gfx, PlayersRight, y,
			              (std::to_string(s.players) + " / " + std::to_string(s.maxPlayers)).c_str(),
			              color);
			DrawText(gfx, MapX, y, FitText(s.map, ModeX - MapX - 8.f).c_str(), color);
			DrawText(gfx, ModeX, y, FitText(s.mode, 68.f).c_str(), color);
			DrawTextRight(gfx, PingRight, y, std::to_string(s.ping).c_str(), color);
		}
		if (count > Rows) {
			// how much of the list this is
			const float track = Rows * RowHeight, length = track * Rows / count;
			gfx.Rect(Left + Width - 5.f, ListTop + (track - length) * first / (count - Rows), 2.f,
			         length, Grey);
		}
		DrawText(gfx, NameX, Top + Height - 26.f,
		         "Cross: join   Square: address   Triangle: refresh   Select: sort   Circle: back",
		         Grey);
	}
} // namespace ps2
