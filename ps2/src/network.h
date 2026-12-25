// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <string>

namespace ps2 {
	/**
	 * The network adapter and what has to be fetched before joining a server.
	 * Everything happens in the background, and one after the other.
	 */
	class Network {
	public:
		enum class State {
			Off,
			Starting,
			/** The console has none, or it does not answer. */
			NoAdapter,
			/** Nothing at the other end of the cable. */
			NoCable,
			/** Waits for a router to give out an address. */
			NoAddress,
			Ready
		};
		/** Why there is `NoAdapter`. */
		enum class Fault {
			Unknown,
			/** Nothing answers at all, not even what every console has. */
			Silent,
			/** A console that can have an adapter, but has none. */
			Empty,
			/** It has a hard disk and no network. */
			NoPort,
			/** It is there, but its driver does not start. */
			Driver
		};
		enum class Job { None, Busy, Done, Failed };
		/** What a job is busy with. */
		enum class Step { Lookup, Connect, Receive };

		virtual ~Network() {}

		/** Turns the adapter on. `automatic` ignores the settings on the memory card. */
		virtual void Start(bool automatic) = 0;
		/**
		 * Somebody is waiting for the adapter: looks for it again every few seconds while
		 * this keeps coming.
		 */
		virtual void Retry() = 0;
		virtual State GetState() const = 0;
		virtual Fault GetFault() const = 0;
		/**
		 * For people: where the settings came from and the address, or what happened if
		 * the adapter did not start.
		 */
		virtual std::string GetDetails() const = 0;

		// None of these ever wait: the game goes on while a job is busy.

		/** Fetches `http://host/path`. A new job takes the place of the last one. */
		virtual void Get(const std::string &host, const std::string &path) = 0;
		/** Finds the address of a server by its name. */
		virtual void Resolve(const std::string &name) = 0;
		virtual Job GetJob() const = 0;
		virtual Step GetStep() const = 0;
		/** For people, after the name of the host: what went wrong with a job that `Failed`. */
		virtual std::string GetProblem() const = 0;
		/** What was fetched, or the address as four numbers. Ends the job. */
		virtual std::string TakeResult() = 0;
		/** Forgets the job, even if it is not done. */
		virtual void Cancel() = 0;

		static const char *Describe(State state);
	};

	/**
	 * The console's `IPCONFIG.DAT`, as written by uLaunchELF: address, netmask and
	 * gateway, separated by blanks. False if it is something else.
	 */
	bool ParseIpConfig(const char *text, std::size_t size, unsigned char (&numbers)[3][4]);

	/** How a job tells the game about itself, and the game stops it. */
	class JobControl {
	public:
		virtual ~JobControl() {}
		virtual bool IsCanceled() const = 0;

		volatile Network::Step step = Network::Step::Lookup;
		/** See `Network::GetProblem`. */
		char problem[112] = "";
		/** No name server has said anything. */
		bool silent = false;
	};

	/** For the ones below: in network byte order. */
	using Ip4 = unsigned int;

	/** Reads four numbers with dots in between. */
	bool ParseIp4(const char *text, Ip4 &address);

	/**
	 * Asks name servers for an address. lwIP has a function for it, but that can take half
	 * a minute, cannot be stopped, and knows only two servers. This one asks the first
	 * `numOwn` servers at once and everybody a second later, and takes the first address.
	 * Waits for it, so it is not for the game's thread.
	 */
	bool ResolveName(JobControl &control, const char *name, const Ip4 *servers, int numServers,
	                 int numOwn, Ip4 &address, int port = 53);

	/**
	 * Gets the body of a web page. Waits until it is there, so it is not for the game's
	 * thread. Returns its size, or -1.
	 */
	int HttpGet(JobControl &control, Ip4 address, int port, const char *host, const char *path,
	            char *out, std::size_t capacity);
} // namespace ps2
