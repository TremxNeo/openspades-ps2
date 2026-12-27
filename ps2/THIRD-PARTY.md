# What else is in the ELF

`openspades.elf` contains the following besides the code of OpenSpades, ZeroSpades and this
port, which is under the GPL, version 3 or later (`LICENSE` at the top of the repository).

| What | From | Licence |
| --- | --- | --- |
| Models, sounds and fonts | OpenSpades' non-GPL package | [ASSETS-LICENSE.md](ASSETS-LICENSE.md) |
| ENet, copyright (c) 2002-2011 Lee Salzman | [`Sources/ENet`](../Sources/ENet) | MIT, [its text](../Sources/ENet/LICENSE) |
| JsonCpp | [`Sources/json`](../Sources/json) | public domain, [its text](../Sources/json/LICENSE) |
| zlib, copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler | [zlib.net](https://zlib.net), through ps2dev | [zlib](licenses/zlib.txt) |
| PS2SDK: the kernel, controller, memory card and network libraries, and the modules `ps2dev9` (copyright (c) 2003 Marcus R. Brown), `smap`, `netman` and `freesd`, copyright 2001-2004, ps2dev, and later contributors | [ps2dev/ps2sdk](https://github.com/ps2dev/ps2sdk) | [Academic Free License 2.0](licenses/AFL-2.0.txt) |
| audsrv: library and module, copyright 2005, ps2dev | [ps2dev/ps2sdk](https://github.com/ps2dev/ps2sdk) | GNU Library GPL 2, used here under the GPL as its section 3 allows |
| gsKit and dmaKit | [ps2dev/gsKit](https://github.com/ps2dev/gsKit) | [Academic Free License 2.0](licenses/AFL-2.0.txt) |
| lwIP, copyright (c) 2001, 2002 Swedish Institute of Computer Science | [lwIP](https://savannah.nongnu.org/projects/lwip/), in PS2SDK's `ps2ip` | [BSD](licenses/lwip.txt) |
| newlib | [ps2dev/newlib](https://github.com/ps2dev/newlib) | [several, all free](licenses/newlib.txt) |
| libgcc and libstdc++ | [GCC](https://gcc.gnu.org) | GPL 3 with the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) |

A build with `WEBRTC=1` also contains these, which `webrtc/get.sh` downloads:

| What | From | Licence |
| --- | --- | --- |
| ngnet and Atyha, copyright (c) 2026 ngspades contributors | [ngspades/ngnet](https://github.com/ngspades/ngnet), [ngspades/atyha](https://github.com/ngspades/atyha) | [MIT](licenses/ngnet-atyha.txt) |
| libjuice 1.7.6, copyright (c) Paul-Louis Ageneau | [paullouisageneau/libjuice](https://github.com/paullouisageneau/libjuice) | [Mozilla Public License 2.0](licenses/MPL-2.0.txt) |
| Mbed TLS 3.6.8, copyright The Mbed TLS Contributors | [Mbed-TLS/mbedtls](https://github.com/Mbed-TLS/mbedtls) | Apache 2.0 or GPL 2 or later, used here [under the GPL](../LICENSE) |
| libsodium 1.0.23, copyright (c) 2013-2026 Frank Denis | [jedisct1/libsodium](https://github.com/jedisct1/libsodium) | [ISC](licenses/libsodium.txt) |
| libsecp256k1 0.8.0, copyright (c) 2013 Pieter Wuille | [bitcoin-core/secp256k1](https://github.com/bitcoin-core/secp256k1) | [MIT](licenses/secp256k1.txt) |
| Certificates of ISRG (Let's Encrypt) and Google Trust Services | [letsencrypt.org](https://letsencrypt.org/certificates/), [pki.goog](https://pki.goog/repository/) | |

The libraries come with ps2dev, the compiler and system libraries for this console, and are
used as they are.
