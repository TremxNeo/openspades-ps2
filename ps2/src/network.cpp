// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "network.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <enet/enet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef _EE
#include <delaythread.h>
#include <ps2ip.h>
#endif

#include "platform.h"

namespace ps2 {
	namespace {
		/** Seconds without any progress until a server counts as dead. */
		constexpr double Patience = 10.;

		void Pause() {
#ifdef _EE
			DelayThread(10000);
#else
			usleep(10000);
#endif
		}

		/** Undoes `Transfer-Encoding: chunked`. */
		int JoinChunks(char *body, int size) {
			int out = 0, in = 0;
			while (in < size) {
				char *end = nullptr;
				const long length = std::strtol(body + in, &end, 16);
				const char *const line =
				  static_cast<const char *>(std::memchr(body + in, '\n', size - in));
				if (!line || end == body + in || length < 0)
					return -1;
				in = static_cast<int>(line + 1 - body);
				if (length == 0)
					return out;
				if (length > size - in)
					return -1;
				std::memmove(body + out, body + in, length);
				out += length;
				in += length + 2;
			}
			return -1;
		}

		bool HasHeader(const char *headers, const char *name, const char *value) {
			const std::size_t length = std::strlen(name);
			for (const char *line = headers; line; line = std::strchr(line, '\n')) {
				if (*line == '\n')
					line++;
				if (strncasecmp(line, name, length) == 0)
					return strncasecmp(line + length + std::strspn(line + length, ": "), value,
					                   std::strlen(value)) == 0;
			}
			return false;
		}

		struct Socket {
			const int number = socket(AF_INET, SOCK_STREAM, 0);
			~Socket() {
				if (number >= 0)
					close(number);
			}
		};
	} // namespace

	const char *Network::Describe(State state) {
		switch (state) {
			case State::Off: return "The network is off.";
			case State::Starting: return "Starting the network...";
			case State::NoAdapter: return "No network adapter found.";
			case State::NoCable: return "Nothing is connected to the network port.";
			case State::NoAddress: return "Waiting for an address from the router...";
			case State::Ready: return "Connected to the network.";
		}
		return "";
	}

	bool ParseIpConfig(const char *text, std::size_t size, unsigned char (&numbers)[3][4]) {
		std::size_t at = 0;
		for (auto &address : numbers) {
			while (at < size && (text[at] == ' ' || text[at] == '\r' || text[at] == '\n' ||
			                     text[at] == '\t'))
				at++;
			for (int i = 0; i < 4; i++) {
				int value = 0, digits = 0;
				for (; at < size && text[at] >= '0' && text[at] <= '9' && digits < 4; at++, digits++)
					value = value * 10 + (text[at] - '0');
				if (digits == 0 || value > 255)
					return false;
				address[i] = static_cast<unsigned char>(value);
				if (i < 3 && (at >= size || text[at++] != '.'))
					return false;
			}
		}
		return numbers[0][0] != 0;
	}

	int HttpGet(unsigned int address, int port, const char *host, const char *path, char *out,
	            std::size_t capacity, const volatile int &canceled) {
		const Socket s;
		if (s.number < 0 || fcntl(s.number, F_SETFL, O_NONBLOCK) < 0)
			return -1;
		sockaddr_in to = {};
		to.sin_family = AF_INET;
		to.sin_port = htons(static_cast<unsigned short>(port));
		to.sin_addr.s_addr = address;

		double last = GetSeconds();
		const auto wait = [&] {
			if (canceled || GetSeconds() - last > Patience)
				return false;
			Pause();
			return true;
		};
		while (connect(s.number, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) < 0) {
			if (errno == EISCONN)
				break;
			if (errno != EINPROGRESS && errno != EALREADY && errno != EWOULDBLOCK)
				return -1;
			if (!wait())
				return -1;
		}

		char request[512];
		// 1.0 keeps the server from sending pieces that have to be put together
		const int length = std::snprintf(request, sizeof(request),
		                                 "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: OpenSpades "
		                                 "(PlayStation 2 port)\r\nConnection: close\r\n\r\n",
		                                 path, host);
		if (length >= static_cast<int>(sizeof(request)))
			return -1;
		for (int sent = 0; sent < length;) {
			const int n = send(s.number, request + sent, length - sent, 0);
			if (n > 0) {
				sent += n;
				last = GetSeconds();
			} else if ((n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) || !wait()) {
				return -1;
			}
		}

		std::size_t size = 0;
		for (;;) {
			if (size + 1 >= capacity)
				return -1; // more than anyone needs
			const int n = recv(s.number, out + size, capacity - 1 - size, 0);
			if (n == 0)
				break;
			if (n > 0) {
				size += n;
				last = GetSeconds();
			} else if ((errno != EAGAIN && errno != EWOULDBLOCK) || !wait()) {
				return -1;
			}
		}
		out[size] = 0;

		int status = 0;
		char *const end = std::strstr(out, "\r\n\r\n");
		if (!end || std::sscanf(out, "HTTP/%*s %d", &status) != 1 || status != 200)
			return -1;
		*end = 0;
		const bool chunked = HasHeader(out, "Transfer-Encoding", "chunked");
		int bodySize = static_cast<int>(out + size - (end + 4));
		if (chunked)
			bodySize = JoinChunks(end + 4, bodySize);
		if (bodySize < 0)
			return -1;
		std::memmove(out, end + 4, bodySize);
		out[bodySize] = 0;
		return bodySize;
	}
} // namespace ps2
