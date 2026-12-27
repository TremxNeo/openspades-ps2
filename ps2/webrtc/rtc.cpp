// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// What `rtc/rtc.h` promises. All of it belongs to whoever holds the one lock. A thread waits
// for the network, and tells the program what has happened while it does not hold the lock.

#include <rtc/rtc.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <pthread.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>

#include "ice.h"
#include "sctp.h"
#include "secure.h"
#include "system.h"
#include "web_socket.h"

namespace {
	pthread_mutex_t mutex;
	pthread_once_t once = PTHREAD_ONCE_INIT;
	void MakeMutex() {
		pthread_mutexattr_t attributes;
		pthread_mutexattr_init(&attributes);
		pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
		pthread_mutex_init(&mutex, &attributes);
		pthread_mutexattr_destroy(&attributes);
	}
} // namespace
void webrtc_lock() {
	pthread_once(&once, MakeMutex);
	pthread_mutex_lock(&mutex);
}
void webrtc_unlock() { pthread_mutex_unlock(&mutex); }

namespace webrtc {
	namespace {
		/** What a message in a data channel is (RFC 8831). */
		enum Kind { Control = 50, Text = 51, Binary = 53, EmptyText = 56, EmptyBinary = 57 };
		enum { OpenChannel = 3, ChannelOpened = 2 };
		/** An offer goes out with what is known by then. */
		constexpr int GatherPatience = 4000;
		constexpr int ConnectPatience = 30000;

		class Lock {
		public:
			Lock() { webrtc_lock(); }
			~Lock() { webrtc_unlock(); }
			Lock(const Lock &) = delete;
			void operator=(const Lock &) = delete;
		};

		rtcLogCallbackFunc logger = nullptr;
		void Log(const std::string &text) {
			if (logger)
				logger(RTC_LOG_ERROR, text.c_str());
		}

		struct Object {
			const int id;
			void *user = nullptr;
			rtcOpenCallbackFunc onOpen = nullptr;
			rtcClosedCallbackFunc onClosed = nullptr;
			rtcErrorCallbackFunc onError = nullptr;
			rtcMessageCallbackFunc onMessage = nullptr;
			rtcStateChangeCallbackFunc onState = nullptr;

			Object();
			virtual ~Object() {}
			virtual bool IsOpen() const { return false; }
			virtual bool Send(const char *, int) { return false; }
			virtual std::size_t GetBuffered() const { return 0; }
		};

		struct Event {
			enum Type { Open, Closed, Error, Text, Binary, State } type;
			int id;
			std::string data;
			int number;
		};

		std::map<int, Object *> objects;
		std::deque<Event> events;
		int lastId = 0;
		bool isRunning = false;
		pthread_t thread;
		/** Whose callback runs, and what waits until it is done. */
		int busyWith = 0;
		pthread_cond_t idle = PTHREAD_COND_INITIALIZER;

		Object::Object() : id(++lastId) { objects[id] = this; }

		void Tell(Event::Type type, int id, std::string data = std::string(), int number = 0) {
			events.push_back({type, id, std::move(data), number});
		}
		template <class T> T *Find(int id) {
			const auto it = objects.find(id);
			return it == objects.end() ? nullptr : dynamic_cast<T *>(it->second);
		}

		// --- web sockets -----------------------------------------------------------------

		struct Socket : Object {
			WebSocket socket;
			bool looksForName = true;

			Socket(bool anyone, int patience) : socket(MakeEvents(), anyone, patience) {}
			WebSocket::Events MakeEvents() {
				WebSocket::Events e;
				e.open = [this] { Tell(Event::Open, id); };
				e.text = [this](const std::string &text) { Tell(Event::Text, id, text); };
				e.closed = [this](const std::string &reason) {
					Tell(Event::Error, id, reason);
					Tell(Event::Closed, id);
				};
				return e;
			}
			bool IsOpen() const override { return socket.IsOpen(); }
			bool Send(const char *data, int size) override {
				return size < 0 && socket.Send(data);
			}
		};

		// --- connections -----------------------------------------------------------------

		struct Peer;
		struct Channel : Object {
			Peer &peer;
			const std::string label;
			const bool ordered;
			const int retries;
			int stream = -1;
			bool open = false;

			Channel(Peer &peer, const char *label, bool ordered, int retries)
			    : peer(peer), label(label), ordered(ordered), retries(retries) {}
			bool IsOpen() const override { return open; }
			bool Send(const char *data, int size) override;
			std::size_t GetBuffered() const override;
		};

		std::string Unescape(const std::string &s) {
			std::string out;
			for (std::size_t i = 0; i < s.size(); i++) {
				if (s[i] == '%' && i + 2 < s.size()) {
					out += static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
					i += 2;
				} else {
					out += s[i];
				}
			}
			return out;
		}

		struct Server {
			std::string host, user, password;
			int port = 3478;
		};
		/** `stun:host:port`, or `turn:user:password@host:port?transport=udp`. */
		bool ReadServer(std::string url, const char *scheme, Server &out) {
			const std::size_t length = std::strlen(scheme);
			if (url.compare(0, length, scheme))
				return false;
			const std::size_t query = url.find('?');
			if (query != std::string::npos) {
				if (url.find("transport=tcp", query) != std::string::npos)
					return false;
				url.resize(query);
			}
			url.erase(0, length);
			const std::size_t at = url.rfind('@');
			if (at != std::string::npos) {
				const std::size_t colon = std::min(url.find(':'), at);
				out.user = Unescape(url.substr(0, colon));
				if (colon < at)
					out.password = Unescape(url.substr(colon + 1, at - colon - 1));
				url.erase(0, at + 1);
			}
			const std::size_t colon = url.find(':');
			if (colon != std::string::npos) {
				out.port = std::atoi(url.c_str() + colon + 1);
				url.resize(colon);
			}
			out.host = url;
			return !out.host.empty() && out.port > 0 && out.port < 65536;
		}

		struct Peer : Object {
			Identity identity;
			juice_agent_t *ice = nullptr;
			std::unique_ptr<Secure> secure;
			std::unique_ptr<Sctp> sctp;
			std::vector<std::unique_ptr<Channel>> channels;
			bool gathered = false, answered = false, isServer = true, over = false;
			std::string otherFingerprint;
			const uint64_t startedAt = webrtc_now();
			uint64_t answeredAt = 0;

			explicit Peer(const rtcConfiguration &c) {
				Server stun;
				std::vector<Server> relays;
				for (int i = 0; i < c.iceServersCount; i++) {
					Server s;
					if (stun.host.empty() && ReadServer(c.iceServers[i], "stun:", s))
						stun = s;
					else if (ReadServer(c.iceServers[i], "turn:", s) && relays.size() < 2)
						relays.push_back(s);
				}
				std::vector<juice_turn_server_t> turn;
				for (const Server &s : relays)
					turn.push_back({s.host.c_str(), s.user.c_str(), s.password.c_str(),
					                static_cast<uint16_t>(s.port)});
				juice_config_t config = {};
				if (!stun.host.empty()) {
					config.stun_server_host = stun.host.c_str();
					config.stun_server_port = static_cast<uint16_t>(stun.port);
				}
				config.turn_servers = turn.data();
				config.turn_servers_count = static_cast<int>(turn.size());
				config.bind_address = c.bindAddress;
				config.user_ptr = this;
				config.cb_state_changed = [](juice_agent_t *, juice_state_t state, void *self) {
					static_cast<Peer *>(self)->OnWay(state);
				};
				config.cb_gathering_done = [](juice_agent_t *, void *self) {
					static_cast<Peer *>(self)->gathered = true;
				};
				config.cb_recv = [](juice_agent_t *, const char *data, std::size_t size, void *self) {
					Peer &p = *static_cast<Peer *>(self);
					// the first byte tells DTLS from anything else (RFC 7983)
					if (p.secure && size && data[0] >= 20 && data[0] <= 63)
						p.secure->Receive(reinterpret_cast<const uint8_t *>(data), size);
				};
				juice_set_log_level(JUICE_LOG_LEVEL_NONE);
				if (identity.IsValid())
					ice = juice_create(&config);
				if (ice && juice_gather_candidates(ice))
					Destroy();
			}
			~Peer() override { Destroy(); }

			/** Not with the lock: a thread of libjuice that looks for a name may want it. */
			void Destroy() {
				if (ice)
					juice_destroy(ice);
				ice = nullptr;
			}

			bool IsReady() const {
				return gathered || webrtc_now() - startedAt >= GatherPatience;
			}

			std::string MakeOffer() {
				char way[JUICE_MAX_SDP_STRING_LEN];
				if (juice_get_local_description(ice, way, sizeof(way)) < 0 ||
				    !std::strstr(way, "a=candidate"))
					return std::string();
				uint32_t number;
				webrtc_random(&number, sizeof(number));
				return "v=0\r\no=rtc " + std::to_string(number) +
				       " 0 IN IP4 127.0.0.1\r\ns=-\r\nt=0 0\r\na=group:BUNDLE 0\r\n"
				       "a=msid-semantic:WMS *\r\n"
				       "m=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\n"
				       "c=IN IP4 0.0.0.0\r\na=mid:0\r\na=sendrecv\r\na=sctp-port:5000\r\n"
				       "a=max-message-size:262144\r\na=setup:actpass\r\na=fingerprint:sha-256 " +
				       identity.GetFingerprint() + "\r\n" + way;
			}

			bool ReadAnswer(const std::string &sdp) {
				const auto find = [&](const char *name) {
					const std::size_t at = sdp.find(name);
					if (at == std::string::npos)
						return std::string();
					const std::size_t from = at + std::strlen(name);
					return sdp.substr(from, sdp.find_first_of("\r\n", from) - from);
				};
				otherFingerprint = find("a=fingerprint:sha-256 ");
				const std::string port = find("a=sctp-port:");
				if (answered || otherFingerprint.empty() || (!port.empty() && port != "5000"))
					return false;
				// it is the one that starts, unless it does not want to
				isServer = find("a=setup:") != "passive";
				answered = true;
				answeredAt = webrtc_now();
				if (juice_set_remote_description(ice, sdp.c_str()) < 0)
					return false;
				juice_set_remote_gathering_done(ice);
				Tell(Event::State, id, "", RTC_CONNECTING);
				return true;
			}

			void OnWay(juice_state_t state) {
				if (state == JUICE_STATE_FAILED)
					End("there is no way to the other side", RTC_FAILED);
				if ((state != JUICE_STATE_CONNECTED && state != JUICE_STATE_COMPLETED) || secure ||
				    over)
					return;
				Secure::Events e;
				e.send = [this](const uint8_t *data, std::size_t size) {
					juice_send(ice, reinterpret_cast<const char *>(data), size);
				};
				e.receive = [this](const uint8_t *data, std::size_t size) {
					if (sctp)
						sctp->Receive(data, size, webrtc_now());
				};
				e.open = [this] { StartChannels(); };
				e.closed = [this](const std::string &reason) { End(reason, RTC_CLOSED); };
				secure.reset(new Secure(e, identity, isServer, otherFingerprint));
			}

			void StartChannels() {
				Sctp::Events e;
				e.send = [this](const uint8_t *data, std::size_t size) {
					secure->Send(data, size);
				};
				e.open = [this] {
					Tell(Event::State, id, "", RTC_CONNECTED);
					// the two sides take turns with the numbers (RFC 8832)
					int stream = isServer ? 1 : 0;
					for (const auto &c : channels) {
						c->stream = stream;
						stream += 2;
						Announce(*c);
					}
				};
				e.message = [this](int stream, uint32_t kind, const std::string &message) {
					Read(stream, kind, message);
				};
				e.closed = [this] { End("the other side has closed the connection", RTC_CLOSED); };
				sctp.reset(new Sctp(e, [] {
					uint32_t r;
					webrtc_random(&r, sizeof(r));
					return r;
				}));
				sctp->Connect(webrtc_now());
			}

			void Announce(const Channel &c) {
				std::string m(12, 0);
				m[0] = OpenChannel;
				m[1] = static_cast<char>((c.ordered ? 0 : 0x80) | (c.retries >= 0 ? 1 : 0));
				const uint32_t retries = c.retries >= 0 ? c.retries : 0;
				for (int i = 0; i < 4; i++)
					m[4 + i] = static_cast<char>(retries >> (24 - 8 * i));
				m[8] = static_cast<char>(c.label.size() >> 8);
				m[9] = static_cast<char>(c.label.size());
				m += c.label;
				sctp->Send(c.stream, Control, m.data(), m.size(), true, -1, webrtc_now());
			}

			void Read(int stream, uint32_t kind, const std::string &message) {
				if (kind == Control) {
					if (!message.empty() && message[0] == OpenChannel) {
						// It may have one of its own. Nothing here would listen to it.
						const char yes = ChannelOpened;
						sctp->Send(stream, Control, &yes, 1, true, -1, webrtc_now());
						return;
					}
				}
				for (const auto &c : channels) {
					if (c->stream != stream)
						continue;
					// its first message can come before the confirmation
					if (!c->open) {
						c->open = true;
						Tell(Event::Open, c->id);
					}
					if (kind == Text || kind == EmptyText)
						Tell(Event::Text, c->id, kind == Text ? message : "");
					else if (kind == Binary || kind == EmptyBinary)
						Tell(Event::Binary, c->id, kind == Binary ? message : "");
				}
			}

			void Update() {
				if (over || !ice)
					return;
				webrtc_ice_update(ice);
				if (secure)
					secure->Update();
				if (sctp)
					sctp->Update(webrtc_now());
				if (answered && !over && (!sctp || !sctp->IsOpen()) &&
				    webrtc_now() - answeredAt > ConnectPatience)
					End("the other side does not answer", RTC_FAILED);
			}

			void End(const std::string &reason, rtcState state) {
				if (over)
					return;
				over = true;
				Log(reason);
				for (const auto &c : channels) {
					if (c->open)
						Tell(Event::Closed, c->id);
					c->open = false;
				}
				Tell(Event::State, id, "", state);
			}

			void Close() {
				if (over)
					return;
				if (sctp)
					sctp->Abort();
				if (secure)
					secure->Close();
				End("closed", RTC_CLOSED);
			}
		};

		bool Channel::Send(const char *data, int size) {
			if (!open || peer.over)
				return false;
			const bool isText = size < 0;
			const std::size_t length = isText ? std::strlen(data) : size;
			const Kind kind = length ? isText ? Text : Binary : isText ? EmptyText : EmptyBinary;
			// there are no empty messages, so one byte stands for one
			return peer.sctp->Send(stream, kind, length ? data : "", length ? length : 1, ordered,
			                       retries, webrtc_now());
		}
		std::size_t Channel::GetBuffered() const {
			return peer.sctp && stream >= 0 ? peer.sctp->GetBufferedAmount(stream) : 0;
		}

		// --- the thread --------------------------------------------------------------------

		/** With the lock, which is not held while a callback runs. */
		void TellProgram() {
			while (!events.empty()) {
				const Event e = std::move(events.front());
				events.pop_front();
				const auto it = objects.find(e.id);
				if (it == objects.end())
					continue;
				const Object &o = *it->second;
				void *const user = o.user;
				const auto onOpen = o.onOpen;
				const auto onClosed = o.onClosed;
				const auto onError = o.onError;
				const auto onMessage = o.onMessage;
				const auto onState = o.onState;
				busyWith = e.id;
				webrtc_unlock();
				if (e.type == Event::Open && onOpen)
					onOpen(e.id, user);
				if (e.type == Event::Closed && onClosed)
					onClosed(e.id, user);
				if (e.type == Event::Error && onError)
					onError(e.id, e.data.c_str(), user);
				if (e.type == Event::Text && onMessage)
					onMessage(e.id, e.data.c_str(), -static_cast<int>(e.data.size()) - 1, user);
				if (e.type == Event::Binary && onMessage)
					onMessage(e.id, e.data.data(), static_cast<int>(e.data.size()), user);
				if (e.type == Event::State && onState)
					onState(e.id, static_cast<rtcState>(e.number), user);
				webrtc_lock();
				busyWith = 0;
				pthread_cond_broadcast(&idle);
			}
		}

		void FindName() {
			for (const auto &o : objects) {
				Socket *const s = dynamic_cast<Socket *>(o.second);
				if (!s || !s->looksForName)
					continue;
				s->looksForName = false;
				const int id = o.first;
				const std::string name = s->socket.GetHost();
				uint32_t address = 0;
				webrtc_unlock();
				webrtc_find_time();
				if (!webrtc_resolve(name.c_str(), &address))
					address = 0;
				webrtc_lock();
				if (Socket *const same = Find<Socket>(id))
					same->socket.Connect(address);
				return;
			}
		}

		void Wait() {
			fd_set readable, writable;
			FD_ZERO(&readable);
			FD_ZERO(&writable);
			int last = -1;
			bool more = false;
			for (const auto &o : objects) {
				int socket = -1;
				if (Socket *const s = dynamic_cast<Socket *>(o.second)) {
					socket = s->socket.GetSocket();
					more = more || s->looksForName;
					if (socket >= 0 && s->socket.WantsToSend())
						FD_SET(socket, &writable);
				} else if (Peer *const p = dynamic_cast<Peer *>(o.second)) {
					socket = p->ice && !p->over ? webrtc_ice_socket(p->ice) : -1;
				}
				if (socket >= 0) {
					FD_SET(socket, &readable);
					last = std::max(last, socket);
				}
			}
			webrtc_unlock();
			timeval time = {};
			time.tv_usec = more ? 0 : 10000;
			if (last < 0)
				usleep(static_cast<useconds_t>(time.tv_usec));
			else
				select(last + 1, &readable, &writable, nullptr, &time);
			webrtc_stir(nullptr, 0);
			webrtc_lock();
		}

		void *Run(void *) {
			webrtc_lock();
			bool isPlaying = false;
			while (!objects.empty()) {
				bool plays = false;
				for (const auto &o : objects) {
					const Peer *const p = dynamic_cast<Peer *>(o.second);
					plays = plays || (p && p->sctp && p->sctp->IsOpen() && !p->over);
				}
				if (plays != isPlaying)
					webrtc_put_packets_first(plays);
				isPlaying = plays;
				FindName();
				Wait();
				for (const auto &o : objects) {
					if (Socket *const s = dynamic_cast<Socket *>(o.second))
						s->socket.Update();
					else if (Peer *const p = dynamic_cast<Peer *>(o.second))
						p->Update();
				}
				TellProgram();
			}
			isRunning = false;
			webrtc_unlock();
			return nullptr;
		}

		/** With the lock. */
		bool Start() {
			if (!isRunning && !webrtc_pthread_create(&thread, nullptr, Run, nullptr)) {
				pthread_detach(thread);
				isRunning = true;
			}
			return isRunning;
		}

		/** With the lock: nothing hears of these any more, and no callback of theirs runs. */
		void Forget(const std::vector<int> &ids) {
			for (int id : ids)
				objects.erase(id);
			if (isRunning && pthread_equal(pthread_self(), thread))
				return;
			while (std::find(ids.begin(), ids.end(), busyWith) != ids.end())
				pthread_cond_wait(&idle, &mutex);
		}
	} // namespace
} // namespace webrtc

// --- the interface --------------------------------------------------------------------------

using namespace webrtc;

void rtcInitLogger(rtcLogLevel level, rtcLogCallbackFunc callback) {
	Lock lock;
	logger = level >= RTC_LOG_ERROR ? callback : nullptr;
}

void rtcSetUserPointer(int id, void *user) {
	Lock lock;
	if (Object *const o = Find<Object>(id))
		o->user = user;
}

int rtcCreatePeerConnection(const rtcConfiguration *config) {
	if (!config)
		return RTC_ERR_INVALID;
	Lock lock;
	if (!Start())
		return RTC_ERR_FAILURE;
	std::unique_ptr<Peer> peer(new Peer(*config));
	if (!peer->ice) {
		objects.erase(peer->id);
		return RTC_ERR_FAILURE;
	}
	return peer.release()->id;
}

int rtcClosePeerConnection(int id) {
	Lock lock;
	Peer *const peer = Find<Peer>(id);
	if (!peer)
		return RTC_ERR_INVALID;
	peer->Close();
	return RTC_ERR_SUCCESS;
}

int rtcDeletePeerConnection(int id) {
	std::unique_ptr<Peer> peer;
	{
		Lock lock;
		peer.reset(Find<Peer>(id));
		if (!peer)
			return RTC_ERR_INVALID;
		peer->Close();
		std::vector<int> ids(1, id);
		for (const auto &c : peer->channels)
			ids.push_back(c->id);
		Forget(ids);
	}
	peer->Destroy();
	return RTC_ERR_SUCCESS;
}

int rtcSetStateChangeCallback(int id, rtcStateChangeCallbackFunc callback) {
	Lock lock;
	Object *const o = Find<Object>(id);
	if (!o)
		return RTC_ERR_INVALID;
	o->onState = callback;
	return RTC_ERR_SUCCESS;
}

int rtcSetRemoteDescription(int id, const char *sdp, const char *type) {
	Lock lock;
	Peer *const peer = Find<Peer>(id);
	if (!peer || !sdp || (type && std::strcmp(type, "answer")))
		return RTC_ERR_INVALID;
	return peer->ReadAnswer(sdp) ? RTC_ERR_SUCCESS : RTC_ERR_FAILURE;
}

int rtcGetLocalDescription(int id, char *buffer, int size) {
	Lock lock;
	Peer *const peer = Find<Peer>(id);
	if (!peer)
		return RTC_ERR_INVALID;
	if (!peer->IsReady())
		return RTC_ERR_NOT_AVAIL;
	const std::string offer = peer->MakeOffer();
	if (offer.empty())
		return RTC_ERR_NOT_AVAIL;
	const int needed = static_cast<int>(offer.size()) + 1;
	if (buffer) {
		if (size < needed)
			return RTC_ERR_TOO_SMALL;
		std::memcpy(buffer, offer.c_str(), needed);
	}
	return needed;
}

int rtcCreateDataChannelEx(int id, const char *label, const rtcDataChannelInit *init) {
	Lock lock;
	Peer *const peer = Find<Peer>(id);
	if (!peer || peer->sctp || !label || std::strlen(label) > 255)
		return RTC_ERR_INVALID;
	const rtcReliability all = {}, &r = init ? init->reliability : all;
	peer->channels.emplace_back(new Channel(
	  *peer, label, !r.unordered, r.unreliable ? static_cast<int>(r.maxRetransmits) : -1));
	return peer->channels.back()->id;
}
int rtcCreateDataChannel(int id, const char *label) {
	return rtcCreateDataChannelEx(id, label, nullptr);
}

int rtcCreateWebSocketEx(const char *url, const rtcWsConfiguration *config) {
	Lock lock;
	std::unique_ptr<Socket> s(new Socket(config && config->disableTlsVerification,
	                                     config ? config->connectionTimeoutMs : 0));
	if (!url || !s->socket.SetUrl(url) || !Start()) {
		objects.erase(s->id);
		return RTC_ERR_INVALID;
	}
	return s.release()->id;
}

int rtcDeleteWebSocket(int id) {
	std::unique_ptr<Socket> s;
	{
		Lock lock;
		s.reset(Find<Socket>(id));
		if (!s)
			return RTC_ERR_INVALID;
		Forget({id});
	}
	return RTC_ERR_SUCCESS;
}

namespace {
	template <class F> int SetCallback(int id, F Object::*which, F callback) {
		Lock lock;
		Object *const o = Find<Object>(id);
		if (!o)
			return RTC_ERR_INVALID;
		o->*which = callback;
		return RTC_ERR_SUCCESS;
	}
} // namespace

int rtcSetOpenCallback(int id, rtcOpenCallbackFunc callback) {
	return SetCallback(id, &Object::onOpen, callback);
}
int rtcSetClosedCallback(int id, rtcClosedCallbackFunc callback) {
	return SetCallback(id, &Object::onClosed, callback);
}
int rtcSetErrorCallback(int id, rtcErrorCallbackFunc callback) {
	return SetCallback(id, &Object::onError, callback);
}
int rtcSetMessageCallback(int id, rtcMessageCallbackFunc callback) {
	return SetCallback(id, &Object::onMessage, callback);
}

int rtcSendMessage(int id, const char *data, int size) {
	Lock lock;
	Object *const o = Find<Object>(id);
	if (!o || !data)
		return RTC_ERR_INVALID;
	return o->Send(data, size) ? RTC_ERR_SUCCESS : RTC_ERR_FAILURE;
}
bool rtcIsOpen(int id) {
	Lock lock;
	const Object *const o = Find<Object>(id);
	return o && o->IsOpen();
}
int rtcGetBufferedAmount(int id) {
	Lock lock;
	const Object *const o = Find<Object>(id);
	return o ? static_cast<int>(o->GetBuffered()) : RTC_ERR_INVALID;
}
