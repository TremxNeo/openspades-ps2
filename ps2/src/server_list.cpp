// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "server_list.h"

#include <algorithm>
#include <cstdlib>
#include <exception>

#include <json/json.h>

#include "language.h"
#ifdef OPENSPADES_WEBRTC
#include "../webrtc/room.h"
#endif

namespace ps2 {
	using namespace colors;

	namespace {
		/**
		 * All of them speak the format of Build and Shoot's. Any of them can be down for a
		 * while, so the game asks all and puts the answers together.
		 */
		constexpr const char *Sources[] = {
		  // a mirror of Build and Shoot's
		  "checkpoint.aos.coffee",
		  // `cl_serverListUrl`
		  "services.buildandshoot.com",
		  // where LSd servers announce themselves
		  "notaburner.mooo.com",
		};
		constexpr int NumSources = 3;
		constexpr const char *ListPath = "/serverlist.json";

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

	namespace {
		constexpr const char *FileHeader = "OpenSpades servers 1\n";
	}

	std::string ServerList::Write() const {
		// a line for each, with tabs in between
		std::string text = FileHeader;
		std::vector<ServerEntry> sorted = servers;
		std::stable_sort(sorted.begin(), sorted.end(), [](const ServerEntry &a, const ServerEntry &b) {
			return a.players > b.players;
		});
		for (const ServerEntry &s : sorted) {
			std::string line;
			for (const std::string *part : {&s.address, &s.version, &s.name, &s.map, &s.mode}) {
				for (char c : *part)
					line += static_cast<unsigned char>(c) < ' ' ? ' ' : c;
				line += '\t';
			}
			line += std::to_string(s.maxPlayers) + '\n';
			if (text.size() + line.size() > MostText)
				break;
			text += line;
		}
		return text;
	}

	void ServerList::Read(const std::string &text) {
		std::size_t start = std::string(FileHeader).size();
		if (text.compare(0, start, FileHeader) != 0)
			return;
		servers.clear();
		// a line without an end was cut off
		for (std::size_t end; (end = text.find('\n', start)) != std::string::npos; start = end + 1) {
			ServerEntry s;
			s.ping = s.players = 0;
			std::size_t at = start;
			for (std::string *part : {&s.address, &s.version, &s.name, &s.map, &s.mode}) {
				const std::size_t tab = text.find('\t', at);
				if (tab == std::string::npos || tab > end)
					break;
				*part = text.substr(at, tab - at);
				at = tab + 1;
			}
			s.maxPlayers = std::atoi(text.c_str() + at);
			if (!s.address.empty() && !s.name.empty())
				servers.push_back(s);
		}
		remembered = true;
		Kept();
	}

	std::set<std::string> ServerList::GetAddresses() const {
		std::set<std::string> out;
		for (const ServerEntry &s : servers)
			out.insert(s.address);
		return out;
	}

	bool ServerList::IsWorthKeeping(bool always) const {
		if (servers.empty() || remembered)
			return false;
		const std::set<std::string> now = GetAddresses();
		std::size_t changes = 0;
		for (const std::string &a : now)
			changes += !kept.count(a);
		for (const std::string &a : kept)
			changes += !now.count(a);
		return changes > (always ? 0 : now.size() / 8);
	}

	void ServerList::Sort() {
		const std::string address =
		  servers.empty() ? std::string() : servers[selected].address;
		std::stable_sort(servers.begin(), servers.end(),
		                 [&](const ServerEntry &a, const ServerEntry &b) {
			                 switch (order) {
				                 case Order::Ping: return a.ping < b.ping;
				                 case Order::Name: return Lower(a.name) < Lower(b.name);
				                 default: return a.players > b.players;
			                 }
		                 });
		if (selected == 0)
			return;
		// more servers must not move what is about to be chosen
		for (std::size_t i = 0; i < servers.size(); i++)
			if (servers[i].address == address)
				selected = i;
		KeepInView();
	}

	void ServerList::Merge(std::vector<ServerEntry> list) {
		if (list.empty()) {
			problems.push_back(Say("{0}: no servers in its answer", Sources[source]));
			return;
		}
		if (!arrived) {
			// instead of the last ones
			if (selected < static_cast<int>(servers.size())) {
				const std::string address = servers[selected].address;
				const auto same = std::find_if(list.begin(), list.end(), [&](const ServerEntry &e) {
					return e.address == address;
				});
				selected = selected && same != list.end() ? same - list.begin() : 0;
			} else {
				selected = 0;
			}
			first = 0;
			servers.swap(list);
			remembered = false;
		} else {
			std::set<std::string> known;
			for (const ServerEntry &s : servers)
				known.insert(s.address);
			for (const ServerEntry &s : list)
				if (known.insert(s.address).second)
					servers.push_back(s);
		}
		arrived++;
		Sort();
	}

	void ServerList::FetchNext() {
		if (source < NumSources) {
			network.Get(Sources[source], ListPath);
			state = State::Fetching;
		} else if (arrived) {
			state = State::Ready;
			failures = 0;
		} else {
			state = State::Failed;
			retry = std::min(5.f * ++failures, 20.f);
		}
	}

	void ServerList::Find(const std::string &address, const std::string &version) {
		network.Cancel();
		chosen = ServerEntry();
		chosen.name = chosen.address = address;
		chosen.version = version;
		state = State::WaitingToFind;
#ifdef OPENSPADES_WEBRTC
		const std::string room = ReadRoomCode(address);
		if (!room.empty()) {
			chosen.address = room;
			// without the password
			chosen.name = address.substr(0, address.find(' '));
			state = State::WaitingToJoin;
		}
#endif
	}

	void ServerList::KeepInView() {
		first = std::max(std::min(first, selected), selected - Rows + 1);
		first = std::max(std::min(first, static_cast<int>(servers.size()) - Rows), 0);
	}

	ServerList::Result ServerList::Update(float dt, const MenuInput::Buttons &buttons) {
		const bool ready = network.GetState() == Network::State::Ready;
		if (network.GetState() == Network::State::NoAdapter)
			network.Retry();
		troubled = ready || network.GetState() == Network::State::Starting ? 0.f : troubled + dt;
		const Network::Job job = network.GetJob();
		const bool over = job == Network::Job::Done || job == Network::Job::Failed;
		switch (state) {
			case State::Waiting:
				if (ready) {
					source = 0;
					arrived = 0;
					FetchNext();
				}
				break;
			case State::Fetching:
				if (over) {
					if (source == 0)
						problems.clear();
					if (job == Network::Job::Done)
						Merge(ParseServerList(network.TakeResult()));
					else
						problems.push_back(std::string(Sources[source]) + ": " +
						                   network.GetProblem());
					source++;
					FetchNext();
				}
				break;
			case State::Failed:
				if ((retry -= dt) <= 0.f)
					state = State::Waiting;
				break;
			case State::WaitingToJoin:
				if (ready) {
					state = State::Waiting;
					return Result::Join;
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
					problems.assign(1, chosen.name + ": " + network.GetProblem());
					const std::string number = network.TakeResult();
					state = servers.empty() || remembered ? State::Waiting : State::Ready;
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
				state = servers.empty() || remembered ? State::Waiting : State::Ready;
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
			network.Cancel();
			chosen = servers[selected];
			if (!ready) {
				state = State::WaitingToJoin;
				return Result::None;
			}
			state = remembered ? State::Waiting : State::Ready;
			return Result::Join;
		}
		return Result::None;
	}

	std::string ServerList::DescribeState() const {
		if (state == State::WaitingToJoin)
			return Tr("Joining when the network is ready...");
		if (network.GetState() != Network::State::Ready)
			return Tr(Network::Describe(network.GetState()));
		switch (state) {
			case State::WaitingToJoin:
			case State::Waiting: return Tr("Getting the list of servers...");
			case State::Fetching:
				if (!arrived)
					return Say(network.GetStep() == Network::Step::Receive ? "Getting the list of {0}..."
					                                                       : "Asking {0}...",
					           Sources[source]);
				break;
			case State::Failed:
				return Tr(servers.empty() ? "The list of servers did not arrive."
				                          : "No new list arrived. This is the last one.");
			case State::WaitingToFind:
			case State::Finding: return Say("Looking for {0}...", chosen.name);
			case State::NotFound: return Say("{0} was not found.", chosen.name);
			case State::Ready: break;
		}
		int players = 0;
		for (const ServerEntry &s : servers)
			players += s.players;
		std::string text =
		  Say(servers.size() == 1 ? "{0} server" : "{0} servers", std::to_string(servers.size())) +
		  ", " + Say(players == 1 ? "{0} player" : "{0} players", std::to_string(players));
		if (state == State::Fetching)
			text += "...";
		else if (!problems.empty() && arrived)
			text += " " + Say("({0} of {1} sites answered)", std::to_string(arrived),
			                  std::to_string(NumSources));
		return text;
	}

	void ServerList::DrawHelp(Gfx &gfx) const {
		std::vector<std::string> lines;
		switch (network.GetState()) {
			case Network::State::NoAdapter:
				switch (network.GetFault()) {
					case Network::Fault::Silent:
						lines = {Tr("The machine itself says that it has no network adapter. Every"),
						         Tr("PlayStation 2 answers something, so this is an emulator, and its"),
						         Tr("own PS2 network adapter is off or could not start."),
						         "",
						         Tr("ARMSX2: pause button, Features, Network Play, \"Online (Sockets)\".")};
						break;
					case Network::Fault::NoPort:
						lines = {Tr("There is an adapter, but only its hard disk is switched on."),
						         Tr("In an emulator, switch on its PS2 network (Ethernet) too.")};
						break;
					case Network::Fault::Driver:
						lines = {Tr("There is an adapter, but the game could not start it."),
						         Tr("Please report the line below.")};
						break;
					default:
						lines = {Tr("The game needs the network port of a slim PlayStation 2,"),
						         Tr("or the network adapter of an older one.")};
						break;
				}
				lines.push_back("");
				lines.push_back(Tr("The game keeps looking for the adapter while you are here."));
				lines.push_back(Tr("Playing offline works without it."));
				if (!network.GetDetails().empty())
					lines.push_back("(" + network.GetDetails() + ")");
				break;
			case Network::State::NoCable:
				lines = {Tr("Connect the network port to a router, or to a PC that"),
				         Tr("shares its internet connection.")};
				break;
			case Network::State::NoAddress:
				lines = {Tr("This takes a few seconds. If it does not go on, the router does not"),
				         Tr("give out addresses (DHCP). uLaunchELF's network settings on"),
				         Tr("a memory card work without that.")};
				break;
			case Network::State::Ready:
				lines = problems;
				if (state == State::Failed) {
					lines.push_back("");
					lines.push_back(
					  Say("Next try in {0} s. Triangle tries again now.",
					      std::to_string(static_cast<int>(std::max(retry, 0.f)) + 1)));
				}
				if (state == State::Failed || state == State::NotFound) {
					lines.push_back(
					  Tr("Square: type the address of a server, and join it without the list."));
					lines.push_back("(" + network.GetDetails() + ")");
				}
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
		DrawText(gfx, NameX, Top + 10.f, Tr("Servers"), White);
		DrawTextRight(gfx, PingRight, Top + 10.f, FitText(DescribeState(), 440.f).c_str(),
		              state == State::Failed || state == State::NotFound ? Red : Grey);

		const uint32_t columns[4] = {order == Order::Name ? White : Grey,
		                             order == Order::Players ? White : Grey, Grey,
		                             order == Order::Ping ? White : Grey};
		const float y0 = Top + 35.f;
		DrawText(gfx, NameX, y0, Tr("Name"), columns[0]);
		DrawTextRight(gfx, PlayersRight, y0, Tr("Players"), columns[1]);
		DrawText(gfx, MapX, y0, Tr("Map"), Grey);
		DrawText(gfx, ModeX, y0, Tr("Mode"), Grey);
		DrawTextRight(gfx, PingRight, y0, "Ping", columns[3]);

		// With last time's servers, one can wait a moment for the network, but not longer.
		const bool trouble = remembered && troubled > 8.f;
		const int count = trouble ? 0 : static_cast<int>(servers.size());
		if (count == 0)
			DrawHelp(gfx);
		for (int i = first; i < count && i < first + Rows; i++) {
			const ServerEntry &s = servers[i];
			const float y = ListTop + (i - first) * RowHeight;
			if (i == selected)
				gfx.Rect(Left + 6.f, y - 1.f, Width - 12.f, RowHeight, Selected);
			// full and empty ones are less interesting
			const uint32_t color = i == selected                                  ? Yellow
			                       : remembered                                 ? White
			                       : s.players == 0 || s.players >= s.maxPlayers ? RGBA(96, 96, 96)
			                                                                     : White;
			DrawText(gfx, NameX, y, FitText(s.name, 226.f).c_str(), color);
			DrawTextRight(gfx, PlayersRight, y,
			              ((remembered ? "-" : std::to_string(s.players)) + " / " +
			               std::to_string(s.maxPlayers))
			                .c_str(),
			              color);
			DrawText(gfx, MapX, y, FitText(s.map, ModeX - MapX - 8.f).c_str(), color);
			DrawText(gfx, ModeX, y, FitText(s.mode, 68.f).c_str(), color);
			DrawTextRight(gfx, PingRight, y, remembered ? "-" : std::to_string(s.ping).c_str(),
			              color);
		}
		if (count > Rows) {
			// how much of the list this is
			const float track = Rows * RowHeight, length = track * Rows / count;
			gfx.Rect(Left + Width - 5.f, ListTop + (track - length) * first / (count - Rows), 2.f,
			         length, Grey);
		}
		DrawText(gfx, NameX, Top + Height - 26.f,
		         Tr("Cross: join   Square: address   Triangle: refresh   Select: sort   Circle: back"),
		         Grey);
	}
} // namespace ps2
