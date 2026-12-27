// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace webrtc {
	/** The key of this side of a connection, and the certificate that goes with it. */
	class Identity {
	public:
		/** A new one, which takes a moment. */
		Identity();
		~Identity();
		bool IsValid() const { return !fingerprint.empty(); }
		/** As in an SDP: `AB:CD:...`, SHA-256. */
		const std::string &GetFingerprint() const { return fingerprint; }

		struct Data;
		const std::unique_ptr<Data> data;

	private:
		std::string fingerprint;
	};

	/** TLS for a stream, or DTLS for datagrams. Something else carries what it makes. */
	class Secure {
	public:
		struct Events {
			std::function<void(const uint8_t *data, std::size_t size)> send;
			/** What the other side has said, one datagram or some of a stream. */
			std::function<void(const uint8_t *data, std::size_t size)> receive;
			std::function<void()> open;
			std::function<void(const std::string &reason)> closed;
		};

		/** To a web server that has to prove its name, unless `anyone` will do. */
		Secure(Events events, const std::string &name, bool anyone);
		/** To somebody who has to have the certificate with this fingerprint. */
		Secure(Events events, const Identity &identity, bool isServer,
		       const std::string &fingerprint);
		~Secure();

		void Receive(const uint8_t *data, std::size_t size);
		/** Goes on with what has been received, or not been answered. */
		void Update();
		bool Send(const void *data, std::size_t size);
		/** Says goodbye. Nothing is called after this. */
		void Close();
		bool IsOpen() const;

	private:
		struct Data;
		const std::unique_ptr<Data> d;
	};
} // namespace webrtc
