// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "web_socket.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <mbedtls/base64.h>

#include "system.h"

namespace webrtc {
	namespace {
		enum Frame { More = 0, Text = 1, Binary = 2, CloseFrame = 8, Ping = 9, Pong = 10 };
		enum { MaxWaiting = 256 * 1024 };

		std::string ToLower(std::string s) {
			for (char &c : s)
				if (c >= 'A' && c <= 'Z')
					c += 'a' - 'A';
			return s;
		}
	} // namespace

	WebSocket::WebSocket(Events events, bool anyone, int patience)
	    : events(std::move(events)), anyone(anyone),
	      giveUpAt(webrtc_now() + (patience > 0 ? patience : 15000)) {}
	WebSocket::~WebSocket() { Close(); }

	bool WebSocket::SetUrl(const std::string &url) {
		const std::string scheme = "wss://";
		if (ToLower(url.substr(0, scheme.size())) != scheme)
			return false;
		const std::size_t slash = std::min(url.find('/', scheme.size()), url.size());
		host = url.substr(scheme.size(), slash - scheme.size());
		path = slash < url.size() ? url.substr(slash) : "/";
		const std::size_t colon = host.find(':');
		if (colon != std::string::npos) {
			port = std::atoi(host.c_str() + colon + 1);
			host.resize(colon);
		}
		const auto isPrintable = [](char c) { return c > ' ' && c < 127; };
		return !host.empty() && port > 0 && port < 65536 &&
		       std::all_of(url.begin(), url.end(), isPrintable);
	}

	void WebSocket::Fail(const std::string &reason) {
		if (state == State::Closed)
			return;
		state = State::Closed;
		if (socket >= 0)
			webrtc_close_socket(socket);
		socket = -1;
		events.closed(reason);
	}

	void WebSocket::Connect(uint32_t address) {
		if (state != State::Waiting)
			return;
		if (!address) {
			Fail("its name is unknown");
			return;
		}
		socket = webrtc_open_socket(1);
		sockaddr_in to = {};
		to.sin_family = AF_INET;
		to.sin_port = htons(static_cast<uint16_t>(port));
		to.sin_addr.s_addr = address;
		if (socket < 0 || (connect(socket, reinterpret_cast<sockaddr *>(&to), sizeof(to)) &&
		                   errno != EINPROGRESS && !webrtc_would_wait())) {
			Fail("no connection");
			return;
		}
		connecting = true;
		state = State::Secure;
		Secure::Events e;
		e.send = [this](const uint8_t *data, std::size_t size) {
			out.append(reinterpret_cast<const char *>(data), size);
		};
		e.receive = [this](const uint8_t *data, std::size_t size) {
			in.append(reinterpret_cast<const char *>(data), size);
			Read();
		};
		e.open = [this] { Ask(); };
		e.closed = [this](const std::string &reason) { Fail(reason); };
		secure.reset(new Secure(e, host, anyone));
	}

	void WebSocket::Ask() {
		unsigned char random[16], text[32];
		std::size_t size = 0;
		webrtc_random(random, sizeof(random));
		mbedtls_base64_encode(text, sizeof(text), &size, random, sizeof(random));
		key.assign(reinterpret_cast<const char *>(text), size);
		state = State::Asking;
		const std::string request =
		  "GET " + path + " HTTP/1.1\r\nHost: " + host +
		  (port == 443 ? "" : ":" + std::to_string(port)) +
		  "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
		  "\r\nSec-WebSocket-Version: 13\r\n\r\n";
		secure->Send(request.data(), request.size());
	}

	bool WebSocket::ReadAnswer() {
		const std::size_t end = in.find("\r\n\r\n");
		if (end == std::string::npos) {
			if (in.size() > 8192)
				Fail("no web socket");
			return false;
		}
		const std::string head = ToLower(in.substr(0, end));
		in.erase(0, end + 4);
		// `Sec-WebSocket-Accept` would only show that no cache has answered. TLS does, too.
		if (head.compare(0, 9, "http/1.1 ") || head.compare(9, 3, "101") ||
		    head.find("\r\nupgrade: websocket") == std::string::npos) {
			Fail("no web socket: " + head.substr(0, std::min<std::size_t>(head.find('\r'), 60)));
			return false;
		}
		state = State::Open;
		events.open();
		return state == State::Open;
	}

	void WebSocket::Read() {
		if (state == State::Asking && !ReadAnswer())
			return;
		while (state == State::Open && ReadFrame())
			;
	}

	bool WebSocket::ReadFrame() {
		const auto at = [this](std::size_t i) { return static_cast<uint8_t>(in[i]); };
		if (in.size() < 2)
			return false;
		const bool last = at(0) & 0x80;
		const int kind = at(0) & 0x0f;
		std::size_t start = 2;
		uint64_t size = at(1) & 0x7f;
		if ((at(0) & 0x70) || (at(1) & 0x80)) {
			Fail("damaged data");
			return false;
		}
		if (size >= 126) {
			const int numBytes = size == 126 ? 2 : 8;
			start += numBytes;
			if (in.size() < start)
				return false;
			size = 0;
			for (int i = 0; i < numBytes; i++)
				size = size << 8 | at(2 + i);
		}
		if (size > MaxMessage || message.size() + size > MaxMessage) {
			Fail("too much at once");
			return false;
		}
		if (in.size() < start + size)
			return false;
		std::string data = in.substr(start, static_cast<std::size_t>(size));
		in.erase(0, start + static_cast<std::size_t>(size));
		switch (kind) {
			case Text:
			case Binary:
			case More:
				if (kind != More) {
					message.clear();
					isText = kind == Text;
				}
				message += data;
				if (last) {
					data.swap(message);
					message.clear();
					if (isText)
						events.text(data);
				}
				break;
			case Ping: SendFrame(Pong, data); break;
			case CloseFrame:
				SendFrame(CloseFrame, data.substr(0, 2));
				Flush();
				Fail("closed");
				return false;
			default: break;
		}
		return true;
	}

	void WebSocket::SendFrame(int kind, const std::string &data) {
		std::string frame(1, static_cast<char>(0x80 | kind));
		const std::size_t size = data.size();
		if (size < 126) {
			frame += static_cast<char>(0x80 | size);
		} else {
			const int numBytes = size < 65536 ? 2 : 8;
			frame += static_cast<char>(0x80 | (numBytes == 2 ? 126 : 127));
			for (int i = numBytes - 1; i >= 0; i--)
				frame += static_cast<char>(static_cast<uint64_t>(size) >> (8 * i));
		}
		char mask[4];
		webrtc_random(mask, sizeof(mask));
		frame.append(mask, 4);
		for (std::size_t i = 0; i < size; i++)
			frame += static_cast<char>(data[i] ^ mask[i & 3]);
		secure->Send(frame.data(), frame.size());
	}

	bool WebSocket::Send(const std::string &text) {
		if (state != State::Open || out.size() + text.size() > MaxWaiting)
			return false;
		SendFrame(Text, text);
		Flush();
		return state == State::Open;
	}

	void WebSocket::Flush() {
		while (socket >= 0 && !connecting && !out.empty()) {
			const int sent = static_cast<int>(
			  send(socket, out.data(), std::min<std::size_t>(out.size(), 4096), 0));
			if (sent > 0) {
				out.erase(0, sent);
				continue;
			}
			if (!webrtc_would_wait())
				Fail("the connection is broken");
			return;
		}
	}

	void WebSocket::Update() {
		if (state == State::Closed || state == State::Waiting)
			return;
		if (state != State::Open && webrtc_now() >= giveUpAt) {
			Fail("no answer");
			return;
		}
		if (connecting) {
			fd_set writable;
			FD_ZERO(&writable);
			FD_SET(socket, &writable);
			timeval none = {};
			if (select(socket + 1, nullptr, &writable, nullptr, &none) <= 0)
				return;
			int error = 0;
			socklen_t size = sizeof(error);
			if (getsockopt(socket, SOL_SOCKET, SO_ERROR, &error, &size) || error) {
				Fail("no connection");
				return;
			}
			connecting = false;
			secure->Update();
		}
		Flush();
		// not for ever, as others wait as well
		for (int i = 0; i < 16 && socket >= 0; i++) {
			static uint8_t buffer[2048];
			const int size = static_cast<int>(recv(socket, buffer, sizeof(buffer), 0));
			if (size > 0) {
				secure->Receive(buffer, size);
				continue;
			}
			if (!size || !webrtc_would_wait())
				Fail("the connection is broken");
			break;
		}
		Flush();
	}

	void WebSocket::Close() {
		if (state == State::Open) {
			SendFrame(CloseFrame, std::string("\x03\xe8", 2));
			secure->Close();
			Flush();
		}
		state = State::Closed;
		if (socket >= 0)
			webrtc_close_socket(socket);
		socket = -1;
	}
} // namespace webrtc
