// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "secure.h"

namespace webrtc {
	/** The client's side of a web socket (RFC 6455) over TLS, for texts only. */
	class WebSocket {
	public:
		struct Events {
			std::function<void()> open;
			std::function<void(const std::string &text)> text;
			std::function<void(const std::string &reason)> closed;
		};
		enum { MaxMessage = 256 * 1024 };

		WebSocket(Events events, bool anyone, int patience);
		~WebSocket();

		/** False if this is no `wss://` address. */
		bool SetUrl(const std::string &url);
		const std::string &GetHost() const { return host; }
		/** Once somebody has found the address of `GetHost`, or 0. */
		void Connect(uint32_t address);

		bool Send(const std::string &text);
		int GetSocket() const { return socket; }
		/** Whether there is something that the socket has not taken yet. */
		bool WantsToSend() const { return connecting || !out.empty(); }
		void Update();
		bool IsOpen() const { return state == State::Open; }
		void Close();

	private:
		enum class State { Waiting, Secure, Asking, Open, Closed };
		Events events;
		const bool anyone;
		const uint64_t giveUpAt;
		State state = State::Waiting;
		std::string host, path;
		int port = 443, socket = -1;
		bool connecting = false;
		std::unique_ptr<Secure> secure;
		std::string out, in, message, key;
		bool isText = false;

		void Ask();
		void Read();
		bool ReadAnswer();
		bool ReadFrame();
		void SendFrame(int kind, const std::string &data);
		void Flush();
		void Fail(const std::string &reason);
	};
} // namespace webrtc
