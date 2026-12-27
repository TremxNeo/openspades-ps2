# For `make WEBRTC=1`: joining a friend's game by its code. `webrtc/get.sh` gets the sources.
#
# Sets WEBRTC_OBJS, and has the rules for them below a folder that the Makefile chooses:
# $(call WEBRTC_RULES,folder,C compiler,C++ compiler,flags)

WEBRTC_SRC ?= webrtc/deps
ifeq ($(wildcard $(WEBRTC_SRC)/mbedtls/.complete),)
$(error Run webrtc/get.sh first)
endif

WEBRTC_INCS := -Iwebrtc -I$(WEBRTC_SRC)/ngnet/include -I$(WEBRTC_SRC)/atyha/c/include \
               -I$(WEBRTC_SRC)/mbedtls/include -I$(WEBRTC_SRC)/libjuice/include \
               -I$(WEBRTC_SRC)/libsodium/src/libsodium/include -I$(WEBRTC_SRC)/secp256k1/include
# Not `mbedtls_config.h`: Mbed TLS would find its own first.
# ngnet brings its own ENet transport, which nobody uses here, but it wants to be linked.
WEBRTC_DEFS := -DMBEDTLS_CONFIG_FILE='"webrtc_mbedtls.h"' -DJUICE_STATIC -DSODIUM_STATIC=1 \
               -DNGNET_CLIENT_WEBRTC -DNGNET_NO_MASTER -DNGNET_ENET_HEADER='<enet/enet.h>'

WEBRTC_OWN    := room rtc sctp secure system web_socket
WEBRTC_OWN_C  := ice no_host sodium
WEBRTC_NGNET  := cfg host json p2p room transport transport_enet transport_rtc
WEBRTC_ATYHA  := crypto directory json membus message nostr pow session util ws_libdatachannel
WEBRTC_JUICE  := addr agent base64 const_time crc32 hash hmac ice juice log stun turn
WEBRTC_SECP   := secp256k1 precomputed_ecmult precomputed_ecmult_gen
WEBRTC_MBED   := aes asn1parse asn1write base64 bignum bignum_core bignum_mod bignum_mod_raw \
                 chacha20 chachapoly cipher cipher_wrap constant_time ecdh ecdsa ecp ecp_curves gcm \
                 md oid pem pk pk_ecc pk_wrap pkparse pkwrite platform platform_util poly1305 rsa \
                 rsa_alt_helpers sha256 sha512 ssl_ciphersuites ssl_client ssl_msg ssl_tls \
                 ssl_tls12_client ssl_tls12_server x509 x509_create x509_crt x509write \
                 x509write_crt
WEBRTC_SODIUM := crypto_aead/chacha20poly1305/aead_chacha20poly1305 \
                 crypto_auth/hmacsha256/auth_hmacsha256 \
                 crypto_core/ed25519/core_ed25519 \
                 crypto_core/ed25519/core_ristretto255 crypto_core/ed25519/ref10/ed25519_ref10 \
                 crypto_core/hchacha20/core_hchacha20 \
                 crypto_hash/sha256/hash_sha256 crypto_hash/sha256/cp/hash_sha256_cp \
                 crypto_hash/sha512/hash_sha512 crypto_hash/sha512/cp/hash_sha512_cp \
                 crypto_onetimeauth/poly1305/donna/poly1305_donna \
                 crypto_onetimeauth/poly1305/onetimeauth_poly1305 \
                 crypto_scalarmult/ristretto255/ref10/scalarmult_ristretto255_ref10 \
                 crypto_stream/chacha20/ref/chacha20_ref crypto_stream/chacha20/stream_chacha20 \
                 crypto_verify/verify sodium/runtime sodium/utils

WEBRTC_OBJS := $(WEBRTC_OWN:%=own/%.o) $(WEBRTC_OWN_C:%=own/%.o) $(WEBRTC_NGNET:%=ngnet/%.o) \
               $(WEBRTC_ATYHA:%=atyha/%.o) $(WEBRTC_JUICE:%=juice/%.o) $(WEBRTC_SECP:%=secp/%.o) \
               $(WEBRTC_MBED:%=mbed/%.o) $(WEBRTC_SODIUM:%=sodium/%.o)

# The threads of ngnet and libjuice need more room than the console gives them, and their names
# are looked up here.
WEBRTC_THREADS := -Dpthread_create=webrtc_pthread_create
WEBRTC_NAMES   := -Dgetaddrinfo=webrtc_getaddrinfo -Dfreeaddrinfo=webrtc_freeaddrinfo \
                  -Dgetnameinfo=webrtc_getnameinfo

define WEBRTC_RULES
$(1)/own/%.o: webrtc/%.cpp
	@mkdir -p $$(dir $$@)
	$(3) $(4) $(WEBRTC_DEFS) $(WEBRTC_INCS) -I$(SRC)/ENet/include $(CXXSTD) -MMD -MP -Wall -c $$< -o $$@
$(1)/own/%.o: webrtc/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) $(WEBRTC_DEFS) $(WEBRTC_INCS) -I$(WEBRTC_SRC)/libjuice/src \
	  -I$(WEBRTC_SRC)/libjuice/include/juice $(WEBRTC_NAMES) -MMD -MP -c $$< -o $$@
$(1)/ngnet/%.o: $(WEBRTC_SRC)/ngnet/src/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) $(WEBRTC_DEFS) $(WEBRTC_INCS) -I$(SRC)/ENet/include $(WEBRTC_THREADS) -w -c $$< -o $$@
$(1)/atyha/%.o: $(WEBRTC_SRC)/atyha/c/src/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) $(WEBRTC_DEFS) $(WEBRTC_INCS) -include webrtc/atyha_time.h -w -c $$< -o $$@
$(1)/juice/%.o: $(WEBRTC_SRC)/libjuice/src/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) -DNO_SERVER $(WEBRTC_DEFS) -I$(WEBRTC_SRC)/libjuice/include/juice $(WEBRTC_INCS) \
	  $(WEBRTC_THREADS) $(WEBRTC_NAMES) -w -c $$< -o $$@
$(1)/secp/%.o: $(WEBRTC_SRC)/secp256k1/src/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) -DENABLE_MODULE_EXTRAKEYS -DENABLE_MODULE_SCHNORRSIG -DECMULT_WINDOW_SIZE=5 \
	  -DCOMB_BLOCKS=2 -DCOMB_TEETH=5 -DUSE_FORCE_WIDEMUL_INT64 $(WEBRTC_INCS) -w -c $$< -o $$@
$(1)/mbed/%.o: $(WEBRTC_SRC)/mbedtls/library/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) $(WEBRTC_DEFS) $(WEBRTC_INCS) -w -c $$< -o $$@
$(1)/sodium/%.o: $(WEBRTC_SRC)/libsodium/src/libsodium/%.c
	@mkdir -p $$(dir $$@)
	$(2) $(4) $(WEBRTC_DEFS) -DCONFIGURED=1 -D_DEFAULT_SOURCE -Iwebrtc/sodium \
	  -I$(WEBRTC_SRC)/libsodium/src/libsodium/include/sodium $(WEBRTC_INCS) -w -c $$< -o $$@
endef
