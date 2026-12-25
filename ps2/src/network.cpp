// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "network.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <enet/enet.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef _EE
#include <delaythread.h>
#include <ps2ip.h>
extern "C" {
#include <ps2sdkapi.h>
}
#else
#include <sys/ioctl.h>
#endif

#include "platform.h"

namespace ps2 {
	namespace {
		/** Seconds without any progress until a server counts as dead. */
		constexpr double Patience = 10.;
		/** The same for all of the answer, which may come in small pieces. */
		constexpr double LongPatience = 40.;
		/** Seconds for all name servers together. */
		constexpr double LookupPatience = 10.;

		/**
		 * Short, because everything that arrives in the meantime takes up lwIP's memory. If
		 * that runs out, packets get lost, and emulators do not send them again.
		 */
		void Pause() {
#ifdef _EE
			DelayThread(3000);
#else
			usleep(3000);
#endif
		}

		int Fail(JobControl &control, const char *format, ...) {
			va_list arguments;
			va_start(arguments, format);
			std::vsnprintf(control.problem, sizeof(control.problem), format, arguments);
			va_end(arguments);
			return -1;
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

		/** What a line of the headers says, or null. */
		const char *FindHeader(const char *headers, const char *name) {
			const std::size_t length = std::strlen(name);
			for (const char *line = std::strchr(headers, '\n'); line; line = std::strchr(line, '\n')) {
				line++;
				if (strncasecmp(line, name, length) == 0 && line[length] == ':')
					return line + length + 1 + std::strspn(line + length + 1, " \t");
			}
			return nullptr;
		}
		bool HasHeader(const char *headers, const char *name, const char *value) {
			const char *const text = FindHeader(headers, name);
			return text && strncasecmp(text, value, std::strlen(value)) == 0;
		}

		struct Socket {
			const int number;
			explicit Socket(int type) : number(socket(AF_INET, type, 0)) {}
			bool SetNonBlocking() const {
				int yes = 1;
#ifdef _EE
				// `fcntl` says that it has worked, but it takes the flag for another one. Then
				// everything here waits for a silent server until the end of time.
				return number >= 0 && _ps2sdk_ioctl(number, FIONBIO, &yes) >= 0;
#else
				return number >= 0 && ioctl(number, FIONBIO, &yes) >= 0;
#endif
			}
			~Socket() {
				if (number >= 0)
					close(number);
			}
		};

		sockaddr_in SocketAddress(Ip4 address, int port) {
			sockaddr_in to = {};
			to.sin_family = AF_INET;
			to.sin_port = htons(static_cast<unsigned short>(port));
			to.sin_addr.s_addr = address;
			return to;
		}

		using Byte = unsigned char;
		constexpr int DnsHeader = 12;

		/** Writes a question for an address. Returns its size, or 0 if this is no name. */
		int WriteQuestion(Byte (&out)[300], unsigned int id, const char *name) {
			// a normal question that the server has to find the whole answer for
			const Byte header[DnsHeader] = {static_cast<Byte>(id >> 8), static_cast<Byte>(id), 1, 0,
			                                0, 1};
			std::memcpy(out, header, DnsHeader);
			int at = DnsHeader;
			while (*name) {
				const std::size_t length = std::strcspn(name, ".");
				if (length == 0 || length > 63 || at + length + 6 > sizeof(out))
					return 0;
				out[at++] = static_cast<Byte>(length);
				std::memcpy(out + at, name, length);
				at += length;
				name += length;
				if (*name == '.')
					name++;
			}
			// the end of the name, type A, class IN
			const Byte end[5] = {0, 0, 1, 0, 1};
			std::memcpy(out + at, end, sizeof(end));
			return at == DnsHeader ? 0 : at + static_cast<int>(sizeof(end));
		}

		/** 1 with an address, 0 if the server does not know it, -1 if it is something else. */
		int ReadAnswer(const Byte *in, int size, const Byte *question, int questionSize, Ip4 &address) {
			if (size < questionSize || in[0] != question[0] || in[1] != question[1] || !(in[2] & 0x80))
				return -1;
			for (int i = DnsHeader; i < questionSize; i++) {
				// some servers change the case
				if (std::tolower(in[i]) != std::tolower(question[i]))
					return -1;
			}
			const auto number = [&](int at) { return in[at] << 8 | in[at + 1]; };
			int at = questionSize;
			for (int left = number(6); left > 0; left--) {
				// a name ends with a zero, or with a reference to another one
				while (at < size && in[at] != 0 && in[at] < 0xc0)
					at += in[at] + 1;
				at += at < size && in[at] ? 2 : 1;
				if (at + 10 > size)
					return 0;
				const int length = number(at + 8);
				if (number(at) == 1 && number(at + 2) == 1 && length == 4 && at + 14 <= size) {
					std::memcpy(&address, in + at + 10, 4);
					return address != 0;
				}
				at += 10 + length;
			}
			return 0;
		}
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

	bool ParseIp4(const char *text, Ip4 &address) {
		unsigned int part[4];
		char rest;
		if (std::sscanf(text, "%3u.%3u.%3u.%3u%c", &part[0], &part[1], &part[2], &part[3], &rest) !=
		    4)
			return false;
		Byte bytes[4];
		for (int i = 0; i < 4; i++) {
			if (part[i] > 255)
				return false;
			bytes[i] = static_cast<Byte>(part[i]);
		}
		std::memcpy(&address, bytes, 4);
		return true;
	}

	bool ResolveName(JobControl &control, const char *name, const Ip4 *servers, int numServers,
	                 int numOwn, Ip4 &address, int port) {
		control.step = Network::Step::Lookup;
		control.silent = false;
		const double start = GetSeconds();
		Byte question[300];
		const unsigned int id = static_cast<unsigned int>(start * 1000.) * 40503u >> 4;
		const int questionSize = WriteQuestion(question, id, name);
		if (questionSize == 0) {
			Fail(control, "this is not a name");
			return false;
		}
		const Socket s(SOCK_DGRAM);
		if (!s.SetNonBlocking()) {
			Fail(control, "no socket is free for the name servers");
			return false;
		}

		constexpr int MaxServers = 8;
		numServers = std::min(numServers, MaxServers);
		bool refused[MaxServers] = {};
		int numRefused = 0;
		double next = 0.;
		for (int round = 0;;) {
			const double time = GetSeconds() - start;
			if (control.IsCanceled())
				return false;
			if (numRefused == numServers) {
				Fail(control, "the name servers do not know this name");
				return false;
			}
			if (time > LookupPatience) {
				control.silent = numRefused == 0;
				Fail(control, "no name server answers (%d asked, %d do not know it)", numServers,
				     numRefused);
				return false;
			}
			// questions and answers can get lost
			if (time >= next) {
				const int count = round == 0 && numOwn > 0 ? numOwn : numServers;
				for (int i = 0; i < count; i++) {
					const sockaddr_in to = SocketAddress(servers[i], port);
					if (!refused[i])
						sendto(s.number, question, questionSize, 0,
						       reinterpret_cast<const sockaddr *>(&to), sizeof(to));
				}
				round++;
				next = time + (round < 4 ? 1. : 2.);
			}

			Byte answer[600];
			sockaddr_in from = {};
			socklen_t fromSize = sizeof(from);
			const int size = recvfrom(s.number, answer, sizeof(answer), 0,
			                          reinterpret_cast<sockaddr *>(&from), &fromSize);
			if (size <= 0) {
				Pause();
				continue;
			}
			for (int i = 0; i < numServers; i++) {
				if (servers[i] != from.sin_addr.s_addr || refused[i])
					continue;
				const int result = ReadAnswer(answer, size, question, questionSize, address);
				if (result > 0)
					return true;
				if (result == 0) {
					refused[i] = true;
					numRefused++;
					// the others may know more
					if (round == 1)
						next = time;
				}
			}
		}
	}

	int HttpGet(JobControl &control, Ip4 address, int port, const char *host, const char *path,
	            char *out, std::size_t capacity) {
		control.step = Network::Step::Connect;
		const Socket s(SOCK_STREAM);
		if (!s.SetNonBlocking())
			return Fail(control, "no socket is free for the connection");
		const sockaddr_in to = SocketAddress(address, port);

		const double start = GetSeconds();
		double last = start;
		const auto wait = [&] {
			const double time = GetSeconds();
			if (control.IsCanceled() || time - last > Patience || time - start > LongPatience)
				return false;
			Pause();
			return true;
		};
		while (connect(s.number, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) < 0) {
			if (errno == EISCONN)
				break;
			if (errno != EINPROGRESS && errno != EALREADY && errno != EWOULDBLOCK)
				return Fail(control, "refuses the connection (%d)", errno);
			if (!wait())
				return Fail(control, "does not answer");
		}

		char request[512];
		// 1.0 keeps the server from sending pieces that have to be put together
		const int length = std::snprintf(request, sizeof(request),
		                                 "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: OpenSpades "
		                                 "(PlayStation 2 port)\r\nConnection: close\r\n\r\n",
		                                 path, host);
		if (length >= static_cast<int>(sizeof(request)))
			return Fail(control, "the address is too long");
		for (int sent = 0; sent < length;) {
			const int n = send(s.number, request + sent, length - sent, 0);
			if (n > 0) {
				sent += n;
				last = GetSeconds();
			} else if ((n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) || !wait()) {
				return Fail(control, "closed the connection (%d)", errno);
			}
		}

		control.step = Network::Step::Receive;
		std::size_t size = 0;
		const char *body = nullptr;
		long bodySize = -1; // as the server has promised it
		int status = 0;
		bool chunked = false;
		for (;;) {
			if (size + 1 >= capacity)
				return Fail(control, "sends too much");
			const int n = recv(s.number, out + size, capacity - 1 - size, 0);
			if (n == 0)
				break;
			if (n < 0) {
				if (errno != EAGAIN && errno != EWOULDBLOCK)
					return Fail(control, "the connection broke off after %d bytes (%d)",
					            static_cast<int>(size), errno);
				if (!wait())
					return Fail(control, "nothing more came after %d bytes",
					            static_cast<int>(size));
				continue;
			}
			size += n;
			last = GetSeconds();
			out[size] = 0;
			if (!body) {
				char *const end = std::strstr(out, "\r\n\r\n");
				if (!end)
					continue;
				*end = 0;
				body = end + 4;
				if (std::sscanf(out, "HTTP/%*s %d", &status) != 1)
					return Fail(control, "does not answer like a web server");
				chunked = HasHeader(out, "Transfer-Encoding", "chunked");
				if (const char *const text = FindHeader(out, "Content-Length"))
					bodySize = std::strtol(text, nullptr, 10);
			}
			// the end of the connection may come much later, or not at all
			if (chunked ? out + size >= body + 5 && !std::strcmp(out + size - 5, "0\r\n\r\n")
			            : bodySize >= 0 && out + size >= body + bodySize)
				break;
		}

		if (!body)
			return Fail(control, "the connection ended after %d bytes", static_cast<int>(size));
		if (status >= 300 && status < 400) {
			const char *const to = FindHeader(out, "Location");
			return Fail(control, to && strncasecmp(to, "https:", 6) == 0
			                       ? "only offers it over HTTPS (%d)"
			                       : "says that it has moved (%d)",
			            status);
		}
		// 520 and up is what Cloudflare says about a server behind it
		if (status != 200)
			return Fail(control, status >= 500 ? "is down at the moment (error %d)" : "error %d",
			            status);
		int received = static_cast<int>(out + size - body);
		if (!chunked && bodySize > received)
			return Fail(control, "the connection ended after %d of %ld bytes", received, bodySize);
		std::memmove(out, body, received + 1);
		if (chunked)
			received = JoinChunks(out, received);
		else if (bodySize >= 0)
			received = static_cast<int>(bodySize);
		if (received < 0)
			return Fail(control, "the answer is not complete");
		out[received] = 0;
		return received;
	}
} // namespace ps2
