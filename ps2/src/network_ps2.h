// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include "network.h"

namespace ps2 {
	/** The built-in network port of a slim PS2, or the adapter of an older one. */
	class Ps2Network : public Network {
	public:
		~Ps2Network() override {}

		void Start(bool automatic) override;
		void Retry() override;
		State GetState() const override { return state; }
		std::string GetDetails() const override;
		void Get(const std::string &host, const std::string &path) override;
		void Resolve(const std::string &name) override;
		Job GetJob() const override;
		std::string TakeResult() override;
		void Cancel() override;

	private:
		volatile State state = State::Off;
		/** Written before `state` becomes `Ready` or `NoAdapter`. */
		char details[96] = "";
		bool automatic = false;
		/** How far `StartAdapter` has come. It goes on from there if it runs again. */
		int modulesLoaded = 0;
		volatile bool wanted = false;
		bool managerReady = false;

		// The job of the thread. The game writes these before it changes `requested`,
		// and reads the result once `finished` has the same number.
		enum { MaxResult = 256 * 1024 };
		char host[128] = "", path[128] = "";
		volatile int requested = 0, finished = 0;
		/** The game does not want the newest job any more. */
		volatile int canceled = 1;
		char *result = nullptr;
		volatile int resultSize = -1;

		static void ThreadMain(void *self);
		bool StartAdapter();
		bool WaitForAddress();
		void DoJob();
		void Queue(const std::string &host, const std::string &path);
	};
} // namespace ps2
