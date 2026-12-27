// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "secure.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>

#include <mbedtls/bignum.h>
#include <mbedtls/debug.h>
#include <mbedtls/ecp.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include "roots.h"
#include "system.h"

namespace webrtc {
	namespace {
		int Dice(void *, unsigned char *out, std::size_t size) {
			webrtc_random(out, size);
			return 0;
		}

		std::string Fingerprint(const mbedtls_x509_buf &certificate) {
			unsigned char hash[32];
			if (mbedtls_sha256(certificate.p, certificate.len, hash, 0))
				return std::string();
			std::string out;
			for (unsigned char c : hash) {
				char hex[4];
				std::snprintf(hex, sizeof(hex), out.empty() ? "%02X" : ":%02X", c);
				out += hex;
			}
			return out;
		}

		const int Suites[] = {MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
		                      MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
		                      MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
		                      MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
		                      MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
		                      MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
		                      0};
	} // namespace

	struct Identity::Data {
		mbedtls_pk_context key;
		mbedtls_x509_crt certificate;
		Data() {
			mbedtls_pk_init(&key);
			mbedtls_x509_crt_init(&certificate);
		}
		~Data() {
			mbedtls_x509_crt_free(&certificate);
			mbedtls_pk_free(&key);
		}
	};

	Identity::Identity() : data(new Data) {
		mbedtls_x509write_cert writer;
		mbedtls_x509write_crt_init(&writer);
		unsigned char serial[16], out[1024];
		webrtc_random(serial, sizeof(serial));
		serial[0] = (serial[0] & 0x3f) | 0x40; // positive, and as long as it says
		int size = -1;
		if (!mbedtls_pk_setup(&data->key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) &&
		    !mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(data->key), Dice,
		                         nullptr) &&
		    !mbedtls_x509write_crt_set_subject_name(&writer, "CN=WebRTC") &&
		    !mbedtls_x509write_crt_set_issuer_name(&writer, "CN=WebRTC") &&
		    !mbedtls_x509write_crt_set_serial_raw(&writer, serial, sizeof(serial)) &&
		    // nobody looks at these, as it is known by its fingerprint
		    !mbedtls_x509write_crt_set_validity(&writer, "20200101000000", "20491231235959")) {
			mbedtls_x509write_crt_set_version(&writer, MBEDTLS_X509_CRT_VERSION_3);
			mbedtls_x509write_crt_set_md_alg(&writer, MBEDTLS_MD_SHA256);
			mbedtls_x509write_crt_set_subject_key(&writer, &data->key);
			mbedtls_x509write_crt_set_issuer_key(&writer, &data->key);
			// it is written to the end of the buffer
			size = mbedtls_x509write_crt_der(&writer, out, sizeof(out), Dice, nullptr);
		}
		mbedtls_x509write_crt_free(&writer);
		if (size > 0 &&
		    !mbedtls_x509_crt_parse_der(&data->certificate, out + sizeof(out) - size, size))
			fingerprint = Fingerprint(data->certificate.raw);
	}
	Identity::~Identity() {}

	struct Secure::Data {
		Events events;
		mbedtls_ssl_config config;
		mbedtls_ssl_context ssl;
		mbedtls_x509_crt roots;
		bool datagrams, ready = false, open = false, over = false;
		/** What the certificate has to be, or empty. */
		std::string fingerprint;
		std::string stream;
		std::size_t taken = 0;
		std::deque<std::string> packets;
		uint64_t timerSoon = 0, timerLate = 0;

		Data(Events e, bool datagrams) : events(std::move(e)), datagrams(datagrams) {
			mbedtls_ssl_config_init(&config);
			mbedtls_ssl_init(&ssl);
			mbedtls_x509_crt_init(&roots);
		}
		~Data() {
			mbedtls_ssl_free(&ssl);
			mbedtls_ssl_config_free(&config);
			mbedtls_x509_crt_free(&roots);
		}

		static int Carry(void *self, const unsigned char *data, std::size_t size) {
			static_cast<Data *>(self)->events.send(data, size);
			return static_cast<int>(size);
		}
		static int Take(void *self, unsigned char *out, std::size_t size) {
			Data &d = *static_cast<Data *>(self);
			if (d.datagrams) {
				if (d.packets.empty())
					return MBEDTLS_ERR_SSL_WANT_READ;
				size = std::min(size, d.packets.front().size());
				std::memcpy(out, d.packets.front().data(), size);
				d.packets.pop_front();
				return static_cast<int>(size);
			}
			size = std::min(size, d.stream.size() - d.taken);
			if (!size)
				return MBEDTLS_ERR_SSL_WANT_READ;
			std::memcpy(out, d.stream.data() + d.taken, size);
			d.taken += size;
			if (d.taken == d.stream.size()) {
				d.stream.clear();
				d.taken = 0;
			}
			return static_cast<int>(size);
		}
		static void SetTimer(void *self, uint32_t soon, uint32_t late) {
			Data &d = *static_cast<Data *>(self);
			d.timerSoon = webrtc_now() + soon;
			d.timerLate = late ? webrtc_now() + late : 0;
		}
		static int GetTimer(void *self) {
			const Data &d = *static_cast<Data *>(self);
			return !d.timerLate ? -1 : webrtc_now() >= d.timerLate ? 2 : webrtc_now() >= d.timerSoon ? 1 : 0;
		}

		bool Prepare(int end) {
			if (mbedtls_ssl_config_defaults(&config, end,
			                                datagrams ? MBEDTLS_SSL_TRANSPORT_DATAGRAM
			                                          : MBEDTLS_SSL_TRANSPORT_STREAM,
			                                MBEDTLS_SSL_PRESET_DEFAULT))
				return false;
			mbedtls_ssl_conf_rng(&config, Dice, nullptr);
			mbedtls_ssl_conf_ciphersuites(&config, Suites);
			mbedtls_ssl_set_bio(&ssl, this, Carry, Take, nullptr);
			return true;
		}

		void Fail(const std::string &reason) {
			if (over)
				return;
			over = true;
			open = false;
			events.closed(reason);
		}

		void Step() {
			if (over)
				return;
			if (!ready) {
				Fail("not enough memory");
				return;
			}
			if (!open) {
				const int result = mbedtls_ssl_handshake(&ssl);
				if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE)
					return;
				if (result) {
					char text[64];
					std::snprintf(text, sizeof(text), "no secure connection (-0x%04x, %x)",
					              static_cast<unsigned>(-result),
					              static_cast<unsigned>(mbedtls_ssl_get_verify_result(&ssl)));
					Fail(text);
					return;
				}
				if (datagrams) {
					const mbedtls_x509_crt *const peer = mbedtls_ssl_get_peer_cert(&ssl);
					if (!peer || fingerprint.empty() || Fingerprint(peer->raw) != fingerprint) {
						mbedtls_ssl_close_notify(&ssl);
						Fail("the other side is somebody else");
						return;
					}
					// Only the greeting has to be cut by this. What comes now is no larger than
					// a packet of `Sctp`, to which this adds a few bytes.
					mbedtls_ssl_set_mtu(&ssl, 1300);
				}
				open = true;
				events.open();
			}
			static unsigned char buffer[MBEDTLS_SSL_IN_CONTENT_LEN];
			while (!over) {
				const int size = mbedtls_ssl_read(&ssl, buffer, sizeof(buffer));
				if (size > 0) {
					events.receive(buffer, size);
				} else if (size == MBEDTLS_ERR_SSL_WANT_READ || size == MBEDTLS_ERR_SSL_WANT_WRITE) {
					return;
				} else {
					Fail(size == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || !size ? "closed"
					                                                        : "damaged data");
				}
			}
		}
	};

	Secure::Secure(Events events, const std::string &name, bool anyone)
	    : d(new Data(std::move(events), false)) {
		if (!d->Prepare(MBEDTLS_SSL_IS_CLIENT))
			return;
		if (anyone) {
			mbedtls_ssl_conf_authmode(&d->config, MBEDTLS_SSL_VERIFY_NONE);
		} else {
			if (mbedtls_x509_crt_parse(&d->roots, reinterpret_cast<const unsigned char *>(Roots),
			                           sizeof(Roots)))
				return;
			mbedtls_ssl_conf_ca_chain(&d->config, &d->roots, nullptr);
			mbedtls_ssl_conf_authmode(&d->config, MBEDTLS_SSL_VERIFY_REQUIRED);
		}
		d->ready = !mbedtls_ssl_setup(&d->ssl, &d->config) &&
		           !mbedtls_ssl_set_hostname(&d->ssl, name.c_str());
	}

	Secure::Secure(Events events, const Identity &identity, bool isServer,
	               const std::string &fingerprint)
	    : d(new Data(std::move(events), true)) {
		d->fingerprint = fingerprint;
		for (char &c : d->fingerprint)
			if (c >= 'a' && c <= 'f')
				c += 'A' - 'a';
		if (!d->Prepare(isServer ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT))
			return;
		// It proves that it has the key. Whose it is, `Step` finds out by the fingerprint.
		mbedtls_ssl_conf_authmode(&d->config, MBEDTLS_SSL_VERIFY_OPTIONAL);
		mbedtls_ssl_conf_handshake_timeout(&d->config, 500, 8000);
		if (mbedtls_ssl_conf_own_cert(&d->config, &identity.data->certificate,
		                              &identity.data->key) ||
		    mbedtls_ssl_setup(&d->ssl, &d->config))
			return;
		if (!isServer && mbedtls_ssl_set_hostname(&d->ssl, nullptr))
			return;
		mbedtls_ssl_set_mtu(&d->ssl, 1200);
		mbedtls_ssl_set_timer_cb(&d->ssl, d.get(), Data::SetTimer, Data::GetTimer);
		d->ready = true;
	}
	Secure::~Secure() {}

	void Secure::Receive(const uint8_t *data, std::size_t size) {
		if (d->over)
			return;
		if (d->datagrams) {
			if (d->packets.size() < 64)
				d->packets.emplace_back(reinterpret_cast<const char *>(data), size);
		} else {
			d->stream.append(reinterpret_cast<const char *>(data), size);
		}
		d->Step();
	}
	void Secure::Update() {
		if (!d->open)
			d->Step();
	}
	bool Secure::Send(const void *data, std::size_t size) {
		const unsigned char *bytes = static_cast<const unsigned char *>(data);
		while (size) {
			if (!d->open || d->over)
				return false;
			const int sent = mbedtls_ssl_write(&d->ssl, bytes, size);
			if (sent <= 0 || (d->datagrams && static_cast<std::size_t>(sent) != size))
				return false;
			bytes += sent;
			size -= sent;
		}
		return true;
	}
	void Secure::Close() {
		if (d->open && !d->over)
			mbedtls_ssl_close_notify(&d->ssl);
		d->over = true;
		d->open = false;
	}
	bool Secure::IsOpen() const { return d->open; }
} // namespace webrtc
