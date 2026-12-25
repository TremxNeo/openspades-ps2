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

		/** Fetches `http://host/path`. There can only be one job at a time. */
		virtual void Get(const std::string &host, const std::string &path) = 0;
		/** Finds the address of a server by its name. */
		virtual void Resolve(const std::string &name) = 0;
		virtual Job GetJob() const = 0;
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

	/**
	 * Gets the body of a web page. Waits until it is there, so it is not for the game's
	 * thread. Returns its size, or -1.
	 * @param address of the host, in network byte order.
	 * @param canceled stops the wait when it is not zero any more.
	 */
	int HttpGet(unsigned int address, int port, const char *host, const char *path, char *out,
	            std::size_t capacity, const volatile int &canceled);
} // namespace ps2
