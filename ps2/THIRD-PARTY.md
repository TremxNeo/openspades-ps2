# What else is in the ELF

`openspades.elf` contains the following besides the code of OpenSpades, ZeroSpades and this
port, which is under the GPL, version 3 or later (`LICENSE` at the top of the repository).

| What | From | Licence |
| --- | --- | --- |
| Models, sounds and fonts | OpenSpades' non-GPL package | [ASSETS-LICENSE.md](ASSETS-LICENSE.md) |
| ENet, copyright (c) 2002-2011 Lee Salzman | [`Sources/ENet`](../Sources/ENet) | MIT, [its text](../Sources/ENet/LICENSE) |
| JsonCpp | [`Sources/json`](../Sources/json) | public domain, [its text](../Sources/json/LICENSE) |
| Zstandard's unpacker, copyright (c) Meta Platforms, Inc. and affiliates | [`Sources/zstd`](../Sources/zstd), from [facebook/zstd](https://github.com/facebook/zstd) 1.5.7 | BSD, [its text](../Sources/zstd/LICENSE) |
| stb_image, by Sean Barrett | [`Sources/stb`](../Sources/stb), from [nothings/stb](https://github.com/nothings/stb) | public domain, or MIT, both at the end of the file |
| The reader for ngmaps, after the one in ngspades' server, copyright (c) 2026 ngspades contributors | [`src/ngmap_reader.cpp`](src/ngmap_reader.cpp), after [ngspades/server](https://github.com/ngspades/server/tree/main/common/ngmap) | MIT, [its text](licenses/ngmap.txt) |
| zlib, copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler | [zlib.net](https://zlib.net), through ps2dev | [zlib](licenses/zlib.txt) |
| PS2SDK: the kernel, controller, memory card and network libraries, and the modules `ps2dev9` (copyright (c) 2003 Marcus R. Brown), `smap`, `netman` and `freesd`, copyright 2001-2004, ps2dev, and later contributors | [ps2dev/ps2sdk](https://github.com/ps2dev/ps2sdk) | [Academic Free License 2.0](licenses/AFL-2.0.txt) |
| audsrv: library and module, copyright 2005, ps2dev | [ps2dev/ps2sdk](https://github.com/ps2dev/ps2sdk) | GNU Library GPL 2, used here under the GPL as its section 3 allows |
| gsKit and dmaKit | [ps2dev/gsKit](https://github.com/ps2dev/gsKit) | [Academic Free License 2.0](licenses/AFL-2.0.txt) |
| lwIP, copyright (c) 2001, 2002 Swedish Institute of Computer Science | [lwIP](https://savannah.nongnu.org/projects/lwip/), in PS2SDK's `ps2ip` | [BSD](licenses/lwip.txt) |
| newlib | [ps2dev/newlib](https://github.com/ps2dev/newlib) | [several, all free](licenses/newlib.txt) |
| libgcc and libstdc++ | [GCC](https://gcc.gnu.org) | GPL 3 with the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) |

The libraries come with ps2dev, the compiler and system libraries for this console, and are
used as they are.
