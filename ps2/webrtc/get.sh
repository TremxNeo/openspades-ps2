#!/bin/sh
# Gets what `make WEBRTC=1` is made of, always the same versions, into the folder given or
# `deps`. Nothing of it is needed for the game without WebRTC.
set -e
cd "$(dirname "$0")"
to=${1:-deps}
mkdir -p "$to"
cd "$to"

# git itself checks that a commit is what its number says
get() {
	[ -f "$1/.complete" ] && return
	rm -rf "$1"
	git init -q "$1"
	git -C "$1" fetch -q --depth 1 "https://github.com/$2" "$3"
	git -C "$1" -c advice.detachedHead=false checkout -q FETCH_HEAD
	touch "$1/.complete"
	echo "$1 $3"
}
get ngnet ngspades/ngnet 7ff8be2c702e8466048e393876c39a4f165f1b4d
get atyha ngspades/atyha 0d4d5d81bcea88b5d69937dbc48b7f7cd78998c6
get libjuice paullouisageneau/libjuice 9924b454794e00237192c799b7d07d9c7b00af2e        # 1.7.6
get libsodium jedisct1/libsodium b31e16007ab367999aa20228e6e47bb069dd0693             # 1.0.23
get secp256k1 bitcoin-core/secp256k1 6e2c8bc4ecdc6e71dbe7a368f360d8d453ce435d             # 0.8.0

# this one has files in its releases that its repository does not have
mbedtls=mbedtls-3.6.8
if [ ! -f mbedtls/.complete ]; then
	rm -rf mbedtls
	mkdir mbedtls
	curl -sSfL -o $mbedtls.tar.bz2 \
	  https://github.com/Mbed-TLS/mbedtls/releases/download/$mbedtls/$mbedtls.tar.bz2
	echo "bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b  $mbedtls.tar.bz2" |
	  if command -v sha256sum >/dev/null; then sha256sum -c -; else shasum -a 256 -c -; fi
	tar xjf $mbedtls.tar.bz2 -C mbedtls --strip-components 1
	rm $mbedtls.tar.bz2
	touch mbedtls/.complete
fi
