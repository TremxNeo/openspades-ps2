// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Reads a map that was sent as an ngmap: the same blocks as a VOXLAP map in about two
// thirds of the bytes. After the decoder of https://github.com/ngspades/server
// (`common/ngmap`, MIT, Copyright (c) 2026 ngspades contributors), which builds a map of its
// own first. There is no memory for a second one here, so this one unpacks piece by piece and
// writes into the `GameMap` at once.
//
// Unpacked, and with its lowest byte first, an ngmap is:
//   u32 signature, u16 width, u16 height, u16 depth, u8 quality,
//   which blocks are solid, for each column, every other row backwards,
//   u32 length of a JPEG file, and that file, which qualities below 100 use,
//   colours, for each 8x8x8 blocks that have any.
// Which blocks have a colour is not written down. It follows from what is solid.

#include <cstring>
#include <memory>
#include <vector>

#include <Client/GameMap.h>
#include <Core/Debug.h>
#include <Core/Exception.h>
#include <Core/IStream.h>
#include <zstd/zstd.h>
#include <zstd/zstd_errors.h>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stb/stb_image.h>
#pragma GCC diagnostic pop

namespace spades {
	namespace client {
		namespace {
			enum { Side = GameMap::DefaultWidth, Layers = GameMap::DefaultDepth };
			/** A map that asks for more memory than this would not fit in any case. */
			enum { LargestWindowBits = 23, LargestJpeg = 1 << 20, LargestAtlas = 1024 * 1024 };

			[[noreturn]] void Corrupt() { SPRaise("The map data is damaged"); }

			class Unpacker {
				struct Free {
					void operator()(ZSTD_DCtx *d) const { ZSTD_freeDCtx(d); }
				};
				std::unique_ptr<ZSTD_DCtx, Free> zstd;
				IStream &source;
				std::vector<uint8_t> packed, unpacked;
				ZSTD_inBuffer in;
				std::size_t position = 0, length = 0;
				bool ended = false;

				/** false after the last byte. The end is what checks the sum of all of them. */
				bool Fill() {
					position = length = 0;
					while (!ended && !length) {
						if (in.pos == in.size) {
							in.size = source.Read(packed.data(), packed.size());
							in.pos = 0;
						}
						const bool nothingLeft = in.size == 0;
						ZSTD_outBuffer out = {unpacked.data(), unpacked.size(), 0};
						const std::size_t result = ZSTD_decompressStream(zstd.get(), &out, &in);
						if (ZSTD_isError(result)) {
							const ZSTD_ErrorCode code = ZSTD_getErrorCode(result);
							if (code == ZSTD_error_memory_allocation ||
							    code == ZSTD_error_frameParameter_windowTooLarge)
								SPRaise("Not enough memory for this map");
							Corrupt();
						}
						length = out.pos;
						ended = result == 0;
						if (nothingLeft && !ended && !length)
							Corrupt();
					}
					return length != 0;
				}

			public:
				explicit Unpacker(IStream &source)
				    : zstd(ZSTD_createDCtx()), source(source), packed(8192), unpacked(16384),
				      in{packed.data(), 0, 0} {
					if (!zstd)
						SPRaise("Not enough memory for this map");
					ZSTD_DCtx_setParameter(zstd.get(), ZSTD_d_windowLogMax, LargestWindowBits);
				}
				inline unsigned U8() {
					if (position == length && !Fill())
						Corrupt();
					return unpacked[position++];
				}
				inline unsigned U16() {
					const unsigned low = U8();
					return low | (U8() << 8);
				}
				uint32_t U32() {
					const uint32_t low = U16();
					return low | (static_cast<uint32_t>(U16()) << 16);
				}
				/** Whatever follows is of no use, but only the end says whether all was right. */
				void Finish() {
					if (position != length || Fill())
						Corrupt();
				}
			};

			struct Colour {
				int r, g, b;
				uint32_t Pack() const {
					return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) |
					       (static_cast<uint32_t>(b) << 16) | (100U << 24);
				}
			};
			Colour ReadColour(Unpacker &in) {
				const int r = in.U8(), g = in.U8(), b = in.U8();
				return {r, g, b};
			}
			Colour Mix(const Colour &a, const Colour &b, int wayOf7) {
				return {7 * a.r + wayOf7 * (b.r - a.r), 7 * a.g + wayOf7 * (b.g - a.g),
				        7 * a.b + wayOf7 * (b.b - a.b)};
			}

			uint64_t ReadColumn(Unpacker &in) {
				uint64_t solid = 0;
				const unsigned form = in.U8();
				if (form & 1U) {
					for (int part = 0; part < 4; part++)
						if (form & (2U << part))
							solid |= static_cast<uint64_t>(in.U16()) << (16 * part);
					return solid;
				}
				// where it changes between air and solid
				bool isSolid = false;
				for (int z = 0; z < Layers; isSolid = !isSolid) {
					const unsigned change = in.U8();
					if (change & 0x80U)
						isSolid = true;
					const int end = change & 0x7f;
					if (end <= z || end > Layers)
						Corrupt();
					if (isSolid)
						solid |= (~0ULL >> (64 - (end - z))) << z;
					z = end;
				}
				return solid;
			}

			/** Bit `z` of `[x][y]`: this block has a colour in the file. */
			typedef uint8_t Cell[8][8];

			/** Blocks with a side in the open have one. The lowest layer is solid, even outside. */
			bool FindColoured(const GameMap &map, int x0, int y0, int z0, Cell &cell) {
				// from the block above the cell to the one below it
				unsigned column[10][10];
				const unsigned ground = z0 + 8 == Layers ? 0x300U : 0U;
				for (int x = 0; x < 10; x++) {
					for (int y = 0; y < 10; y++) {
						const int mapX = x0 + x - 1, mapY = y0 + y - 1;
						uint64_t solid = 0;
						if (mapX >= 0 && mapY >= 0 && mapX < Side && mapY < Side) {
							solid = map.GetSolidMapWrapped(mapX, mapY);
							solid = z0 ? solid >> (z0 - 1) : solid << 1;
						}
						column[x][y] = (static_cast<unsigned>(solid) & 0x3ffU) | ground;
					}
				}
				unsigned any = 0;
				for (int x = 0; x < 8; x++) {
					for (int y = 0; y < 8; y++) {
						const unsigned self = column[x + 1][y + 1];
						const unsigned hidden = column[x][y + 1] & column[x + 2][y + 1] &
						                        column[x + 1][y] & column[x + 1][y + 2] &
						                        (self >> 1) & (self << 1);
						cell[x][y] = static_cast<uint8_t>((self & ~hidden) >> 1);
						any |= cell[x][y];
					}
				}
				return any != 0;
			}

			/** Pictures of 8x8 colours for the sides of cells, from the last row of them up. */
			class Atlas {
				struct Free {
					void operator()(unsigned char *p) const { stbi_image_free(p); }
				};
				std::unique_ptr<unsigned char, Free> pixels;
				int width = 0, height = 0, used = 0;

			public:
				void Read(Unpacker &in) {
					const uint32_t size = in.U32();
					if (!size)
						return;
					if (size > LargestJpeg)
						Corrupt();
					std::vector<uint8_t> file(size);
					for (uint8_t &byte : file)
						byte = static_cast<uint8_t>(in.U8());
					int parts;
					if (!stbi_info_from_memory(file.data(), static_cast<int>(size), &width, &height,
					                           &parts) ||
					    width < 8 || height < 8 || ((width | height) & 7))
						Corrupt();
					if (width > LargestAtlas / height)
						SPRaise("Not enough memory for this map");
					pixels.reset(stbi_load_from_memory(file.data(), static_cast<int>(size), &width,
					                                   &height, &parts, 3));
					if (!pixels)
						Corrupt();
				}
				void Next(Colour (&picture)[8][8]) {
					const int across = width / 8, row = pixels ? used / across : 0;
					if (!pixels || row >= height / 8)
						Corrupt();
					const int left = used++ % across * 8, bottom = height - row * 8 - 1;
					for (int u = 0; u < 8; u++)
						for (int v = 0; v < 8; v++) {
							const unsigned char *const p =
							  pixels.get() + ((bottom - v) * width + left + u) * 3;
							picture[u][v] = {p[0], p[1], p[2]};
						}
				}
			};

			/** The colours of one cell. `set` is called with each of its blocks and the colour. */
			template <class F> void ReadCell(Unpacker &in, Atlas &atlas, const Cell &cell, F set) {
				const unsigned form = in.U8();
				const int kind = form & 0xf, way = form & 0xf0;
				auto forEach = [&](auto colourOf) {
					for (int x = 0; x < 8; x++)
						for (int y = 0; y < 8; y++)
							for (int z = 0; z < 8; z++)
								if ((cell[x][y] >> z) & 1)
									set(x, y, z, colourOf(x, y, z));
				};
				if (kind == 0) {
					const Colour all = ReadColour(in);
					forEach([&](int, int, int) { return all; });
				} else if (kind <= 3) {
					// one colour for each step along an axis
					const int axis = kind - 1;
					auto along = [axis](int x, int y, int z) { return axis == 0 ? x : axis == 1 ? y : z; };
					Colour line[8] = {};
					if (way == 0x00) {
						const Colour first = ReadColour(in), last = ReadColour(in);
						for (int i = 0; i < 8; i++) {
							const Colour c = Mix(first, last, i);
							line[i] = {c.r / 7, c.g / 7, c.b / 7};
						}
					} else if (way == 0x20) {
						unsigned used = 0;
						for (int x = 0; x < 8; x++)
							for (int y = 0; y < 8; y++)
								if (cell[x][y])
									used |= axis == 0 ? 1U << x : axis == 1 ? 1U << y : cell[x][y];
						for (int i = 0; i < 8; i++)
							if ((used >> i) & 1)
								line[i] = ReadColour(in);
					} else {
						Corrupt();
					}
					forEach([&](int x, int y, int z) { return line[along(x, y, z)]; });
				} else if (kind <= 6) {
					// a picture that is the same all the way through
					const int axis = kind - 4;
					Colour picture[8][8] = {};
					if (way == 0x00) {
						Colour corners[4];
						for (Colour &c : corners)
							c = ReadColour(in);
						for (int u = 0; u < 8; u++) {
							const Colour a = Mix(corners[0], corners[1], u);
							const Colour b = Mix(corners[2], corners[3], u);
							for (int v = 0; v < 8; v++) {
								const Colour c = Mix(a, b, v);
								picture[u][v] = {c.r / 49, c.g / 49, c.b / 49};
							}
						}
					} else if (way == 0x10) {
						atlas.Next(picture);
					} else if (way == 0x20) {
						uint8_t used[8] = {};
						for (int x = 0; x < 8; x++)
							for (int y = 0; y < 8; y++) {
								if (axis == 2)
									used[x] |= cell[x][y] ? 1U << y : 0U;
								else
									used[axis == 0 ? y : x] |= cell[x][y];
							}
						for (int u = 0; u < 8; u++)
							for (int i = 0; i < 8; i++) {
								const int v = (u & 1) ? 7 - i : i;
								if ((used[u] >> v) & 1)
									picture[u][v] = ReadColour(in);
							}
					} else {
						Corrupt();
					}
					forEach([&](int x, int y, int z) {
						return axis == 0 ? picture[y][z] : axis == 1 ? picture[x][z] : picture[x][y];
					});
				} else if (kind == 7 && way == 0x10) {
					// each block has its own, in one line that winds through the cell
					for (int x = 0; x < 8; x++)
						for (int i = 0; i < 8; i++) {
							const int y = (x & 1) ? 7 - i : i;
							for (int j = 0; j < 8; j++) {
								const int z = (i & 1) ? 7 - j : j;
								if ((cell[x][y] >> z) & 1)
									set(x, y, z, ReadColour(in));
							}
						}
				} else {
					Corrupt();
				}
			}
		} // namespace

		GameMap *GameMap::LoadNGMap(IStream *stream, std::function<void(int)> onProgress) {
			SPADES_MARK_FUNCTION();

			Unpacker in(*stream);
			if (in.U32() != 0x1145148aU)
				Corrupt();
			const unsigned width = in.U16(), height = in.U16(), depth = in.U16(), quality = in.U8();
			if (width != Side || height != Side || depth != Layers)
				SPRaise("Unsupported map size");
			if (quality < 1 || quality > 100)
				Corrupt();

			auto map = Handle<GameMap>::New();
			// a column is counted once for its shape and once for its colours
			auto progress = [&](int rows) {
				if (onProgress)
					onProgress(rows * (Side / 2));
			};
			for (int y = 0; y < Side; y++) {
				for (int i = 0; i < Side; i++)
					map->solidMap[(y & 1) ? Side - 1 - i : i][y] = ReadColumn(in);
				if ((y & 7) == 7)
					progress(y + 1);
			}

			Atlas atlas;
			atlas.Read(in);

			for (int y0 = 0; y0 < Side; y0 += 8) {
				for (int x0 = 0; x0 < Side; x0 += 8) {
					Cell cells[Layers / 8];
					uint64_t coloured[8][8] = {};
					unsigned used = 0;
					for (int i = 0; i < Layers / 8; i++) {
						if (!FindColoured(*map, x0, y0, i * 8, cells[i]))
							continue;
						used |= 1U << i;
						for (int x = 0; x < 8; x++)
							for (int y = 0; y < 8; y++)
								coloured[x][y] |= static_cast<uint64_t>(cells[i][x][y]) << (i * 8);
					}
					// room for all colours of a column at once, so that none has to move
					constexpr uint64_t Lowest = 1ULL << (Layers - 1), AboveIt = Lowest >> 1;
					for (int x = 0; x < 8; x++) {
						for (int y = 0; y < 8; y++) {
							const uint64_t solid = map->solidMap[x0 + x][y0 + y];
							uint64_t &mask = coloured[x][y];
							mask &= solid;
							if (mask & AboveIt)
								mask |= solid & Lowest;
							map->colors.Reserve(x0 + x, y0 + y, mask);
						}
					}
					for (int i = 0; i < Layers / 8; i++) {
						// up and down in turns
						const int layer = (x0 & 8) ? Layers / 8 - 1 - i : i;
						if (!((used >> layer) & 1))
							continue;
						ReadCell(in, atlas, cells[layer], [&](int x, int y, int z, const Colour &c) {
							z += layer * 8;
							if ((coloured[x][y] >> z) & 1)
								map->colors.Set(x0 + x, y0 + y, z, c.Pack());
						});
					}
					// the lowest layer looks like the one above it, as in `Load`
					for (int x = 0; x < 8; x++)
						for (int y = 0; y < 8; y++)
							if ((coloured[x][y] & AboveIt) && (coloured[x][y] & Lowest))
								map->colors.Set(x0 + x, y0 + y, Layers - 1,
								                map->colors.Get(x0 + x, y0 + y, Layers - 2));
				}
				progress(Side + y0 + 8);
			}
			in.Finish();
			return std::move(map).Unmanage();
		}
	} // namespace client
} // namespace spades
