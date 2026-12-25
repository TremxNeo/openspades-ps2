// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "network_ps2.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <delaythread.h>
#include <kernel.h>
#include <libmc.h>
#include <loadfile.h>
#include <netdb.h>
#include <sifrpc.h>
extern "C" {
#include <netman.h>
#include <ps2ip.h>
}

#include "iop/adapter_probe.h"
#include "memory_card.h"

extern "C" {
extern unsigned char ps2dev9_irx[], netman_irx[], smap_irx[], adapter_probe_irx[];
extern unsigned int size_ps2dev9_irx, size_netman_irx, size_smap_irx, size_adapter_probe_irx;
}

namespace ps2 {
	namespace {
		/** Before the game, which never gives up the processor for long. */
		constexpr int ThreadPriority = 0x38;
		unsigned char stack[0x4000] __attribute__((aligned(16)));

		const struct Module {
			const char *name;
			unsigned char *data;
			const unsigned int *size;
		} Modules[] = {{"ps2dev9", ps2dev9_irx, &size_ps2dev9_irx},
		               {"netman", netman_irx, &size_netman_irx},
		               {"smap", smap_irx, &size_smap_irx}};
		constexpr int NumModules = 3;

		ip4_addr Address(const unsigned char (&n)[4]) {
			ip4_addr a;
			IP4_ADDR(&a, n[0], n[1], n[2], n[3]);
			return a;
		}

		bool IsLinkUp() {
			return NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, nullptr, 0, nullptr, 0) ==
			       NETMAN_NETIF_ETH_LINK_STATE_UP;
		}

		/** Asks for one of the `PROBE_` values. -1 if that does not work. */
		int Probe(char what) {
			const char arguments[2] = {what, 0};
			int answer = 0;
			const int id =
			  SifExecModuleBuffer(adapter_probe_irx, size_adapter_probe_irx, sizeof(arguments),
			                      arguments, &answer);
			const int value = PROBE_VALUE(answer);
			return id < 0 || value == PROBE_NONSENSE ? -1 : value;
		}

		void Pause(int milliseconds) { DelayThread(milliseconds * 1000); }
	} // namespace

	void Ps2Network::Start(bool automatic) {
		if (state != State::Off)
			return;
		this->automatic = automatic;
		if (!result)
			result = static_cast<char *>(std::malloc(MaxResult));
		ee_thread_t info = {};
		info.func = reinterpret_cast<void *>(&ThreadMain);
		info.stack = stack;
		info.stack_size = sizeof(stack);
		info.gp_reg = &_gp;
		info.initial_priority = ThreadPriority;
		const int thread = result ? CreateThread(&info) : -1;
		if (thread < 0) {
			state = State::NoAdapter;
			return;
		}
		state = State::Starting;
		StartThread(thread, this);
	}

	void Ps2Network::Retry() { wanted = true; }

	void Ps2Network::ThreadMain(void *self) {
		Ps2Network &n = *static_cast<Ps2Network *>(self);
		// an emulator can get its adapter while the game runs
		while (!n.StartAdapter()) {
			n.state = State::NoAdapter;
			n.wanted = false;
			Pause(3000);
			while (!n.wanted)
				Pause(100);
		}
		for (;;) {
			// the cable may come out at any time
			const bool ready = n.WaitForAddress();
			if (n.requested != n.finished && (ready || n.canceled))
				n.DoJob();
			Pause(50);
		}
	}

	bool Ps2Network::Investigate(const char *driver, int id, int answer) {
		const int revision = Probe(PROBE_REVISION), slot = Probe(PROBE_SLOT),
		          power = Probe(PROBE_POWER);
		const int kind = revision & 0xf0;
		const bool known = revision >= 0 && (kind == 0x20 || kind == 0x30);
		// the first models have a PC card slot, which has two of these bits
		const bool there = known && (kind == 0x20 ? (slot & 3) != 3 : !(slot & 1));
		// its own registers must be left alone while it is off
		const bool on = there && kind == 0x30 && (power & 5) == 5;
		const int chip = on ? Probe(PROBE_CHIP) : 0, parts = on ? Probe(PROBE_PARTS) : 0;
		const int before = there ? Probe(PROBE_DRIVER) : 0;

		fault = revision < 0 ? Fault::Unknown
		        : !known     ? Fault::Silent
		        : !there     ? Fault::Empty
		        : on && !(parts & 1) ? Fault::NoPort
		                             : Fault::Driver;
		std::snprintf(details, sizeof(details), "%s %d %d, bay %x %x %x, chip %x %x, %d, look %d",
		              driver, id, answer, revision, slot, power, chip, parts, before, looks);
		// ps2dev9 does not start twice, but another one does as well
		return there && before == 1 && !std::strcmp(driver, "ps2dev9");
	}

	bool Ps2Network::StartAdapter() {
		looks++;
		for (; modulesLoaded < NumModules; modulesLoaded++) {
			const Module &m = Modules[modulesLoaded];
			int answer = 0;
			const int id = SifExecModuleBuffer(m.data, *m.size, 0, nullptr, &answer);
			// a driver that does not want to stay says "not there"
			if ((id < 0 || (answer & 3) == 1) && !Investigate(m.name, id, answer))
				return false;
		}
		fault = Fault::Driver;
		if (!managerReady) {
			const int error = NetManInit();
			if (error) {
				std::snprintf(details, sizeof(details), "NetManInit: %d", error);
				return false;
			}
			managerReady = true;
		}

		unsigned char numbers[3][4] = {{169, 254, 0, 1}, {255, 255, 0, 0}, {0, 0, 0, 0}};
		bool fixed = false;
		if (!automatic) {
			// uLaunchELF keeps its settings on either card
			char text[128];
			for (int port = 0; port < 2 && !fixed; port++) {
				const int size =
				  ReadCardFile(port, "SYS-CONF/IPCONFIG.DAT", text, sizeof(text));
				unsigned char found[3][4];
				if (size > 0 && ParseIpConfig(text, size, found)) {
					std::memcpy(numbers, found, sizeof(numbers));
					fixed = true;
				}
			}
		}
		ip4_addr ip = Address(numbers[0]), mask = Address(numbers[1]),
		         gateway = Address(numbers[2]);
		ps2ipInit(&ip, &mask, &gateway);

		t_ip_info info;
		if (ps2ip_getconfig(const_cast<char *>("sm0"), &info) < 0) {
			std::snprintf(details, sizeof(details), "no interface");
			return false;
		}
		if (fixed) {
			// uLaunchELF has no setting for this. A router or a PC that shares its
			// connection usually answers itself.
			ip_addr_t server = gateway;
			dns_setserver(0, &server);
		} else {
			info.dhcp_enabled = 1;
			ps2ip_setconfig(&info);
		}
		std::snprintf(details, sizeof(details), "%s",
		              fixed ? "uLaunchELF's settings" : "automatic settings");
		return true;
	}

	bool Ps2Network::WaitForAddress() {
		if (!IsLinkUp()) {
			// it takes a few seconds after the start
			static int tries = 0;
			if (state == State::Ready || state == State::NoAddress || ++tries > 120)
				state = State::NoCable;
			return false;
		}
		t_ip_info info;
		if (ps2ip_getconfig(const_cast<char *>("sm0"), &info) < 0)
			return false;
		if (info.dhcp_enabled && info.dhcp_status != DHCP_STATE_BOUND) {
			state = State::NoAddress;
			return false;
		}
		if (state != State::Ready) {
			// public name servers for what the network has not named, or as a second try
			static const unsigned char open[2][4] = {{1, 1, 1, 1}, {8, 8, 8, 8}};
			for (int i = 0; i < 2; i++) {
				if (!ip_addr_isany(dns_getserver(i)))
					continue;
				ip_addr_t server = Address(open[i]);
				dns_setserver(i, &server);
			}

			const u8 *const a = reinterpret_cast<const u8 *>(&info.ipaddr);
			char *const end = std::strstr(details, ", ");
			const int at = end ? end - details : std::strlen(details);
			std::snprintf(details + at, sizeof(details) - at, ", %d.%d.%d.%d", a[0], a[1], a[2],
			              a[3]);
			state = State::Ready;
		}
		return true;
	}

	void Ps2Network::DoJob() {
		const int job = requested;
		int size = -1;
		if (!canceled) {
			const hostent *const entry = gethostbyname(host);
			if (entry && entry->h_addr_list[0]) {
				unsigned int address;
				std::memcpy(&address, entry->h_addr_list[0], 4);
				if (path[0]) {
					size = HttpGet(address, 80, host, path, result, MaxResult, canceled);
				} else {
					const u8 *const a = reinterpret_cast<const u8 *>(&address);
					size =
					  std::snprintf(result, MaxResult, "%d.%d.%d.%d", a[0], a[1], a[2], a[3]);
				}
			}
		}
		resultSize = size;
		asm volatile("" ::: "memory");
		finished = job;
	}

	std::string Ps2Network::GetDetails() const {
		return state == State::Ready || state == State::NoAdapter ? details : std::string();
	}

	void Ps2Network::Queue(const std::string &h, const std::string &p) {
		// the last one may still be busy giving up
		Cancel();
		while (requested != finished && state != State::NoAdapter && state != State::Off)
			Pause(5);
		std::snprintf(host, sizeof(host), "%s", h.c_str());
		std::snprintf(path, sizeof(path), "%s", p.c_str());
		canceled = 0;
		asm volatile("" ::: "memory");
		requested = finished + 1;
	}
	void Ps2Network::Get(const std::string &h, const std::string &p) { Queue(h, p); }
	void Ps2Network::Resolve(const std::string &name) { Queue(name, ""); }
	void Ps2Network::Cancel() { canceled = 1; }

	Network::Job Ps2Network::GetJob() const {
		if (canceled)
			return Job::None;
		if (state == State::NoAdapter)
			return Job::Failed;
		if (requested != finished)
			return Job::Busy;
		return resultSize >= 0 ? Job::Done : Job::Failed;
	}

	std::string Ps2Network::TakeResult() {
		std::string out;
		if (GetJob() == Job::Done)
			out.assign(result, resultSize);
		Cancel();
		return out;
	}
} // namespace ps2
