// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Fetching from name servers and web servers that do everything wrong. They all run
// inside of this program.
#include "check.h"

#include <atomic>
#include <cstring>
#include <functional>
#include <thread>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../src/network.h"
#include "../src/platform.h"

using namespace ps2;

namespace {
	struct Control : JobControl {
		double cancelAt = 0.;
		bool IsCanceled() const override { return cancelAt != 0. && GetSeconds() > cancelAt; }
	};

	/** A socket at some free port of this computer. */
	int Open(int type, const char *address, int &port) {
		const int s = socket(AF_INET, type, 0);
		sockaddr_in at = {};
		at.sin_family = AF_INET;
		at.sin_addr.s_addr = inet_addr(address);
		at.sin_port = htons(port);
		socklen_t size = sizeof(at);
		if (bind(s, reinterpret_cast<sockaddr *>(&at), size) < 0 ||
		    getsockname(s, reinterpret_cast<sockaddr *>(&at), &size) < 0)
			Check(false, "a port for the test is free");
		port = ntohs(at.sin_port);
		return s;
	}

	/** What a web page server does with the one connection that it gets. */
	int Fetch(const std::function<void(int)> &serve, Control &control, std::string &page) {
		int port = 0;
		const int s = Open(SOCK_STREAM, "127.0.0.1", port);
		listen(s, 1);
		std::thread server([&] {
			const int client = accept(s, nullptr, nullptr);
			char request[1000];
			if (recv(client, request, sizeof(request), 0) > 0)
				serve(client);
			close(client);
		});
		static char out[20000];
		const int size =
		  HttpGet(control, inet_addr("127.0.0.1"), port, "example.org", "/list", out, sizeof(out));
		server.join();
		close(s);
		page.assign(out, size > 0 ? size : 0);
		return size;
	}
	void Send(int client, const std::string &text) {
		send(client, text.data(), text.size(), MSG_NOSIGNAL);
	}

	/** Answers or not, like the letter says. */
	struct NameServer {
		std::atomic<int> questions{0};
		int number;
		std::thread thread;
		NameServer(const char *address, int &port, char kind)
		    : number(Open(SOCK_DGRAM, address, port)), thread([this, kind] {
			      unsigned char q[600];
			      sockaddr_in from;
			      socklen_t size = sizeof(from);
			      for (int n; (n = recvfrom(number, q, 500, 0, reinterpret_cast<sockaddr *>(&from),
			                                &size)) > 0;) {
				      questions++;
				      if (kind == 's' || (kind == 'l' && questions < 2))
					      continue;
				      q[2] |= 0x80;
				      if (kind == 'x') {
					      q[3] = 3;
				      } else if (kind == 'j') {
					      // one more name than there is, and it refers to itself
					      q[7] = 9;
					      q[n++] = 0xc0;
				      } else {
					      // another name first, and then the address
					      const unsigned char answers[] = {0xc0, 12, 0, 5, 0, 1, 0, 0, 0, 9, 0, 3,
					                                       1,    'a', 0, 0xc0, 12, 0, 1, 0, 1, 0,
					                                       0,    0, 9, 0, 4, 10, 20, 30, 40};
					      q[7] = 2;
					      std::memcpy(q + n, answers, sizeof(answers));
					      n += sizeof(answers);
				      }
				      sendto(number, q, n, 0, reinterpret_cast<sockaddr *>(&from), size);
			      }
		      }) {}
		~NameServer() {
			shutdown(number, SHUT_RDWR);
			thread.join();
			close(number);
		}
	};
} // namespace

void CheckNetwork() {
	std::string page;
	const std::string body(9000, 'x'),
	  head = "HTTP/1.1 200 OK\r\nX-Content-Length: 3\r\nContent-Length: 9000\r\n\r\n";
	{
		Control c;
		const double start = GetSeconds();
		std::atomic<bool> done{false};
		Check(Fetch(
		        [&](int client) {
			        Send(client, head.substr(0, 20));
			        usleep(50000);
			        Send(client, head.substr(20) + body);
			        // and it does not hang up
			        for (int i = 0; i < 100 && !done; i++) {
				        char rest;
				        done = recv(client, &rest, 1, MSG_DONTWAIT) == 0;
				        usleep(10000);
			        }
		        },
		        c, page) == 9000 &&
		        page == body && GetSeconds() - start < 0.9,
		      "a page is complete without the end of the connection");
	}
	{
		Control c;
		Check(Fetch([&](int client) { Send(client, head + body.substr(0, 4000)); }, c, page) < 0 &&
		        std::strstr(c.problem, "4000 of 9000"),
		      "half of a page is not a page");
	}
	{
		Control c;
		Check(Fetch(
		        [&](int client) {
			        Send(client, "HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\n\r\n5\r\nabcde\r\n");
			        Send(client, "3;x=y\r\nfgh\r\n0\r\n\r\n");
		        },
		        c, page) == 8 &&
		        page == "abcdefgh",
		      "a page in pieces is put together");
	}
	{
		Control c;
		Check(Fetch([&](int client) { Send(client, "HTTP/1.1 503 No\r\n\r\nsorry"); }, c, page) < 0 &&
		        std::strstr(c.problem, "503"),
		      "an error of the web server is not a page");
	}
	{
		Control c;
		Check(Fetch(
		        [&](int client) {
			        Send(client, "HTTP/1.1 301 No\r\nLocation: https://example.org/\r\n\r\n");
		        },
		        c, page) < 0 &&
		        std::strstr(c.problem, "HTTPS"),
		      "nor is a place that needs HTTPS");
	}
	{
		Control c;
		const double start = GetSeconds();
		c.cancelAt = start + 0.2;
		Check(Fetch([&](int) { usleep(300000); }, c, page) < 0 && GetSeconds() - start < 1.,
		      "a silent server can be given up at any time");
	}
	{
		Control c;
		int port = 0;
		close(Open(SOCK_STREAM, "127.0.0.1", port));
		char out[100];
		Check(HttpGet(c, inet_addr("127.0.0.1"), port, "example.org", "/", out, sizeof(out)) < 0 &&
		        c.problem[0],
		      "nobody at the other end is a problem with a name");
	}

	const Ip4 servers[3] = {inet_addr("127.0.0.1"), inet_addr("127.0.0.2"), inet_addr("127.0.0.3")};
	const Ip4 right = inet_addr("10.20.30.40");
	{
		int port = 0;
		NameServer own("127.0.0.1", port, 'a'), open("127.0.0.2", port, 'a');
		Control c;
		Ip4 address = 0;
		Check(ResolveName(c, "example.org", servers, 2, 1, address, port) && address == right &&
		        open.questions == 0,
		      "the network's own name server is enough");
		Check(!ResolveName(c, "no..name", servers, 2, 1, address, port) &&
		        !ResolveName(c, "", servers, 2, 1, address, port) &&
		        !ResolveName(c, std::string(300, 'a').c_str(), servers, 2, 1, address, port),
		      "what is not a name does no harm");
	}
	{
		int port = 0;
		NameServer silent("127.0.0.1", port, 's'), junk("127.0.0.2", port, 'j'),
		  open("127.0.0.3", port, 'l');
		Control c;
		Ip4 address = 0;
		Check(ResolveName(c, "example.org", servers, 3, 1, address, port) && address == right &&
		        open.questions == 2,
		      "silence, nonsense and lost packets do not matter if one server answers");
	}
	{
		int port = 0;
		NameServer first("127.0.0.1", port, 'x'), second("127.0.0.2", port, 'x');
		Control c;
		Ip4 address = 0;
		const double start = GetSeconds();
		Check(!ResolveName(c, "example.org", servers, 2, 1, address, port) && !c.silent &&
		        GetSeconds() - start < 0.5,
		      "a name that nobody knows takes no time");
	}
	{
		int port = 0;
		NameServer silent("127.0.0.1", port, 's');
		Control c;
		Ip4 address = 0;
		c.cancelAt = GetSeconds() + 0.1;
		Check(!ResolveName(c, "example.org", servers, 1, 1, address, port) && !c.silent,
		      "a silent name server can be given up at any time");
		c.cancelAt = 0.;
		Check(!ResolveName(c, "example.org", servers, 1, 1, address, port) && c.silent &&
		        silent.questions >= 5,
		      "and it is asked again, but not forever");
	}
}
