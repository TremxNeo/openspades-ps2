// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <tcpip.h>

#include "network.h"

namespace ps2 {
	/** The built-in network port of a slim PS2, or the adapter of an older one. */
	class Ps2Network : public Network, private JobControl {
	public:
		~Ps2Network() override {}

		void Start(bool automatic) override;
		void Retry() override;
		State GetState() const override { return state; }
		Fault GetFault() const override { return fault; }
		std::string GetDetails() const override;
		void Get(const std::string &host, const std::string &path) override;
		void Resolve(const std::string &name) override;
		Job GetJob() const override;
		Step GetStep() const override { return step; }
		std::string GetProblem() const override { return problem; }
		std::string TakeResult() override;
		void Cancel() override;

	private:
		volatile State state = State::Off;
		// written before `state` becomes `Ready` or `NoAdapter`
		volatile Fault fault = Fault::Unknown;
		char details[96] = "";
		/** How often it has looked for the adapter. */
		int looks = 0;
		bool automatic = false;
		/** uLaunchELF's settings, if they are used. */
		bool hasFixed = false;
		ip4_addr fixed[3];
		/** When automatic settings were asked for because those do not work, or 0. */
		double triedAutomatic = 0.;
		/** How far `StartAdapter` has come. It goes on from there if it runs again. */
		int modulesLoaded = 0;
		volatile bool wanted = false;
		bool managerReady = false;

		/** Who to ask for names: `numOwn` that belong to this network, and public ones. */
		Ip4 nameServers[5] = {};
		int numNameServers = 0, numOwn = 0;
		/** The last names that were found, in case one of them is not found again. */
		static constexpr int NumNames = 4;
		struct KnownName {
			char name[128];
			Ip4 address;
		} names[NumNames] = {};
		int nextName = 0;

		// The job of the thread. The game never waits for it: a new job or `Cancel` changes
		// `requested`, and the thread gives up the last one as soon as it sees that. The game
		// cannot run while the thread copies `host` and `path`, as the thread comes first, and
		// it writes them while there is no job. It reads the result once `finished` has the
		// number of its job.
		enum { MaxResult = 256 * 1024 };
		char host[128] = "", path[128] = "";
		volatile int requested = 0, finished = 0;
		volatile bool hasJob = false;
		/** What the thread is busy with. */
		int current = 0;
		char *result = nullptr;
		volatile int resultSize = -1;

		bool IsCanceled() const override { return requested != current; }

		static void ThreadMain(void *self);
		bool StartAdapter();
		/** Finds out why a driver did not start. True if the game can go on without it. */
		bool Investigate(const char *driver, int id, int answer);
		bool WaitForAddress();
		/** Changes to other settings while the network is on. */
		void UseFixed(bool use);
		void FindNameServers(const t_ip_info &info);
		void DoJob();
		int DoJob(const char *host, const char *path);
		void Queue(const std::string &host, const std::string &path);
	};
} // namespace ps2
