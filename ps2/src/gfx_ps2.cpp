// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "gfx_ps2.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <malloc.h>
#include <stdexcept>

#include <dmaKit.h>
#include <ee_regs.h>
#include <kernel.h>
#include <timer.h>

#include "world_view.h"

namespace ps2 {
	namespace {
		// GIF tags: a list of vertices, plain image data, or register writes
		constexpr u64 FormatPacked = 0, FormatRegisterList = 1, FormatImage = 2;
		constexpr u64 RegRgbaq = 1, RegSt = 2, RegUv = 3, RegXyz2 = 5, RegAd = 14, RegNop = 15;
		constexpr u64 PrimTriangle = 3, PrimTriangleStrip = 4, PrimSprite = 6;

		constexpr u64 GifTag(u64 loops, u64 format, u64 numRegisters) {
			return loops | (1U << 15) | (format << 58) | ((numRegisters & 15) << 60);
		}
		constexpr u64 PrimGouraud = 1 << 3;
		/** `fst`: texture coordinates are texels (UV) and not perspective-correct (ST). */
		constexpr u64 Prim(u64 type, bool textured, bool blend, bool fst) {
			return type | (static_cast<u64>(textured) << 4) | (static_cast<u64>(blend) << 6) |
			       (static_cast<u64>(fst) << 8);
		}
		constexpr u64 DmaTag(u64 quadwords, u64 id, u64 address) {
			return quadwords | (id << 28) | (address << 32);
		}
		constexpr u64 DmaContinue = 1, DmaReference = 3, DmaEnd = 7;

		constexpr u64 Blend = GS_SETREG_ALPHA(0, 1, 0, 1, 0);    // towards the new colour
		constexpr u64 BlendAdd = GS_SETREG_ALPHA(0, 2, 0, 1, 0); // on top of the old one
		constexpr u64 DepthAlways = GS_SETREG_TEST(0, 0, 0, 0, 0, 0, 1, 1);
		constexpr u64 DepthNearer = GS_SETREG_TEST(0, 0, 0, 0, 0, 0, 1, 2);
		constexpr u64 Bilinear = GS_SETREG_TEX1(1, 0, 1, 1, 0, 0, 0);
		constexpr u64 Nearest = GS_SETREG_TEX1(1, 0, 0, 0, 0, 0, 0);

		constexpr float ZMax = 65535.f;

		// The GS samples pixels at their top left corner; the game means the centre.
		inline u64 PositionX(float x) {
			return static_cast<u32>(static_cast<int>(x * 16.f) + (2048 * 16 - 8));
		}
		inline u64 PositionY(float y) {
			return static_cast<u32>(static_cast<int>(y * 16.f) + (2048 * 16 - 8));
		}
		inline u64 Position(float x, float y, u32 z = 0) {
			return PositionX(x) | (PositionY(y) << 16) | (static_cast<u64>(z) << 32);
		}
		inline u64 Texel(float u, float v) {
			return static_cast<u32>(static_cast<int>(u * 16.f)) |
			       (static_cast<u64>(static_cast<u32>(static_cast<int>(v * 16.f))) << 16);
		}
		inline u32 FloatBits(float v) {
			u32 bits;
			std::memcpy(&bits, &v, 4);
			return bits;
		}

		// --- showing finished frames, from the vertical blank interrupt --------------
		volatile bool flipPending = false;
		volatile u64 nextDisplay = 0;

		int OnVblank(int) {
			if (flipPending && (*GS_CSR & 2)) {
				*GS_DISPFB1 = nextDisplay;
				*GS_DISPFB2 = nextDisplay;
				flipPending = false;
			}
			ExitHandler();
			return 0;
		}

		void WaitForDma() {
			while (*R_EE_D2_CHCR & 0x100) {
			}
		}
	} // namespace

	Ps2Gfx::Ps2Gfx(Settings::Video video) {
		gs = gsKit_init_global();
		gs->Width = static_cast<int>(ViewW);
		gs->PSM = GS_PSM_CT32;
		gs->PSMZ = GS_PSMZ_16S;
		gs->ZBuffering = GS_SETTING_ON;
		gs->DoubleBuffering = GS_SETTING_ON;

		dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF,
		            D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
		dmaKit_chan_init(DMA_CHANNEL_GIF);
		SetMode(video);

		for (u64 *&packet : packets) {
			packet = static_cast<u64 *>(memalign(64, PacketSize));
			if (!packet)
				throw std::bad_alloc();
		}

		AddIntcHandler(INTC_VBLANK_S, OnVblank, 0);
		EnableIntc(INTC_VBLANK_S);
	}

	void Ps2Gfx::SetVideo(Settings::Video video) {
		// let the last frame finish
		while (flipPending) {
		}
		WaitForDma();
		DisableIntc(INTC_VBLANK_S);
		SetMode(video);
		EnableIntc(INTC_VBLANK_S);
	}

	void Ps2Gfx::SetMode(Settings::Video video) {
		int height = static_cast<int>(ViewH);
		gs->Interlace = GS_NONINTERLACED;
		gs->Field = GS_FRAME;
		gs->ZBuffering = GS_SETTING_ON;
		switch (video) {
			case Settings::Video::Interlaced480:
				// 60 Hz on PAL consoles too: their taller picture would not fit into VRAM
				gs->Mode = GS_MODE_NTSC;
				gs->Interlace = GS_INTERLACED;
				gs->Field = GS_FIELD;
				break;
			case Settings::Video::Progressive480: gs->Mode = GS_MODE_DTV_480P; break;
			case Settings::Video::Progressive720:
				// Two 1280 pixels wide pictures do not fit into VRAM, so the GS doubles
				// every pixel sideways. Even so, they leave only 1/10 of it: the world
				// picture and the depth buffer share a small area, and are used piece by
				// piece.
				gs->Mode = GS_MODE_DTV_720P;
				gs->ZBuffering = GS_SETTING_OFF;
				height = 720;
				break;
		}
		gs->Height = height;
		scaleY = height / ViewH;
		gsKit_init_screen(gs);

		auto allocate = [&](int width, int height, int format) {
			const u32 address = gsKit_vram_alloc(gs, gsKit_texture_size(width, height, format),
			                                     GSKIT_ALLOC_USERBUFFER);
			if (address == GSKIT_ALLOC_ERROR)
				throw std::runtime_error("out of video memory");
			return address / 256;
		};
		if (gs->ZBuffering == GS_SETTING_ON) {
			worldLinesLog2 = 10;
			worldBase = allocate(WorldView::Rows, 1 << worldLinesLog2, GS_PSM_CT32);
			depthPage = gs->ZBuffer / 8192;
			bandHeight = height;
		} else {
			// 32 pages of 8 KiB, and 30 for a depth buffer of 640x192
			worldLinesLog2 = 8;
			worldBase = allocate(WorldView::Rows, 1 << worldLinesLog2, GS_PSM_CT32);
			depthPage = worldBase / 32;
			bandHeight = 192;
		}
		sheetBase = allocate(SheetSize, SheetSize, GS_PSM_T8);
		minimapBase = allocate(MinimapSize, MinimapSize, GS_PSM_CT16);
		paletteBase = allocate(16, 16, GS_PSM_CT32);

		// the display starts out on buffer 0
		drawBuffer = 1;
		*GS_CSR = 2;
	}

#pragma mark - Packets

	inline u64 Ps2Gfx::At(float x, float y, u32 z) const { return Position(x, y * scaleY, z); }

	void Ps2Gfx::OpenDma() {
		dmaTag = cursor;
		cursor += 2;
		gifTag = nullptr;
	}

	void Ps2Gfx::CloseDma() {
		dmaTag[0] = DmaTag((cursor - dmaTag) / 2 - 1, DmaContinue, 0);
		dmaTag[1] = 0;
	}

	void Ps2Gfx::Reference(const void *data, int quadwords) {
		CloseDma();
		*cursor++ = DmaTag(quadwords, DmaReference, reinterpret_cast<u32>(data));
		*cursor++ = 0;
		OpenDma();
	}

	void Ps2Gfx::SetRegisters(const u64 (*values)[2], int count) {
		*cursor++ = GifTag(count, FormatPacked, 1);
		*cursor++ = RegAd;
		for (int i = 0; i < count; i++) {
			*cursor++ = values[i][0];
			*cursor++ = values[i][1];
		}
		gifTag = nullptr;
	}

	void Ps2Gfx::Begin() {
		// the packet from two frames ago has been drawn: `End` waited for it
		cursor = packets[packetIndex];
		limit = cursor + PacketSize / sizeof(u64) - 64;
		state = State::None;
		SetSqueeze(1.f, 0.f);
		OpenDma();

		const u64 setup[][2] = {
		  {GS_SETREG_FRAME(gs->ScreenBuffer[drawBuffer] / 8192, gs->Width / 64, GS_PSM_CT32, 0),
		   GS_FRAME_1},
		  {GS_SETREG_XYOFFSET(2048 * 16, 2048 * 16), GS_XYOFFSET_1},
		  {GS_SETREG_SCISSOR(0, gs->Width - 1, 0, gs->Height - 1), GS_SCISSOR_1},
		  {1, GS_PRMODECONT},
		  {1, GS_COLCLAMP},
		  {0, GS_DTHE},
		  {0, GS_PABE},
		  {0, GS_FBA_1},
		  {GS_SETREG_TEXA(0x80, 0, 0x80), GS_TEXA},
		  {GS_SETREG_CLAMP(1, 1, 0, 0, 0, 0), GS_CLAMP_1},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
	}

	void Ps2Gfx::End() {
		// `limit` leaves room for this
		const u64 finish[][2] = {{0, GS_FINISH}};
		SetRegisters(finish, 1);
		dmaTag[0] = DmaTag((cursor - dmaTag) / 2 - 1, DmaEnd, 0);
		dmaTag[1] = 0;

		const u32 start = static_cast<u32>(GetTimerSystemTime());
		while (flipPending) {
			// the buffer to draw to is still being shown, or its frame being drawn
		}
		WaitForDma();
		waitTime = static_cast<float>(static_cast<u32>(GetTimerSystemTime()) - start) /
		           static_cast<float>(kBUSCLK);

		FlushCache(0); // write everything back to memory
		*GS_CSR = 2;   // forget the last FINISH
		nextDisplay = (gs->ScreenBuffer[drawBuffer] / 8192) | ((gs->Width / 64) << 9) |
		              (GS_PSM_CT32 << 15);
		*R_EE_D2_QWC = 0;
		*R_EE_D2_TADR = reinterpret_cast<u32>(packets[packetIndex]);
		flipPending = true;
		asm volatile("sync.l");
		*R_EE_D2_CHCR = 0x105; // from memory, chain mode, start
		asm volatile("sync.l");

		drawBuffer ^= 1;
		packetIndex ^= 1;
	}

	void Ps2Gfx::UploadImage(const void *data, u32 base, int bufferWidth, int format, int width,
	                         int height, int quadwords, bool copy) {
		const u64 setup[][2] = {
		  // let whatever was drawn from or to this memory finish
		  {0, GS_TEXFLUSH},
		  {GS_SETREG_BITBLTBUF(0, 0, 0, base, bufferWidth, format), GS_BITBLTBUF},
		  {0, GS_TRXPOS},
		  {GS_SETREG_TRXREG(width, height), GS_TRXREG},
		  {0, GS_TRXDIR},
		};
		SetRegisters(setup, 5);
		const char *from = static_cast<const char *>(data);
		while (quadwords > 0) {
			const int part = quadwords > 0x4000 ? 0x4000 : quadwords;
			quadwords -= part;
			*cursor++ = GifTag(part, FormatImage, 0);
			*cursor++ = 0;
			if (copy) {
				std::memcpy(cursor, from, part * 16);
				cursor += part * 2;
			} else {
				Reference(from, part);
			}
			from += part * 16;
		}
		const u64 flush[][2] = {{0, GS_TEXFLUSH}};
		SetRegisters(flush, 1);
	}

#pragma mark - Drawing

	void Ps2Gfx::SetSheet(const Assets &assets) {
		const Assets::Blob sheet = assets.GetSheet();
		const u32 *palette = reinterpret_cast<const u32 *>(sheet.data + SheetSize * SheetSize);
		// the GS stores the second and third row of every 32 colours the other way round
		u32 swizzled[256] __attribute__((aligned(16)));
		for (int i = 0; i < 256; i++) {
			const int row = (i >> 3) & 3;
			swizzled[row == 1 ? i + 8 : row == 2 ? i - 8 : i] = palette[i];
		}
		UploadImage(swizzled, paletteBase, 1, GS_PSM_CT32, 16, 16, 64, true);
		UploadImage(sheet.data, sheetBase, SheetSize / 64, GS_PSM_T8, SheetSize, SheetSize,
		            SheetSize * SheetSize / 16, false);
		state = State::Other;
	}

	void Ps2Gfx::World(const uint32_t *pixels, int lines, const WorldVertex *vertices, int count) {
		const int capacity = 1 << worldLinesLog2;
		if (lines <= capacity) {
			WorldPart(pixels, 0, lines, vertices, count);
			return;
		}
		// only some of the lines at a time, with those next to them for the filter
		auto low = [&](int i) {
			return std::min(std::min(vertices[i].v, vertices[i + 1].v), vertices[i + 2].v) - 1.f;
		};
		auto high = [&](int i) {
			return std::max(std::max(vertices[i].v, vertices[i + 1].v), vertices[i + 2].v) + 1.f;
		};
		for (int i = 0, end; i < count; i = end) {
			const int first =
			  std::max(0, std::min(static_cast<int>(low(i)), lines - capacity));
			for (end = i + 3; end < count; end += 3)
				if ((first > 0 && low(end) < first) ||
				    (first + capacity < lines && high(end) > first + capacity))
					break;
			WorldPart(pixels + first * WorldView::Rows, first, capacity, vertices + i, end - i);
		}
	}

	void Ps2Gfx::WorldPart(const uint32_t *pixels, int firstLine, int lines,
	                       const WorldVertex *vertices, int count) {
		if (count <= 0 || !HasRoom(count * 3 + 64))
			return;
		UploadImage(pixels, worldBase, WorldView::Rows / 64, GS_PSM_CT32, WorldView::Rows, lines,
		            lines * (WorldView::Rows / 4), false);
		const u64 setup[][2] = {
		  // 256 texels wide, colours and alpha as they are
		  {GS_SETREG_TEX0(worldBase, WorldView::Rows / 64, GS_PSM_CT32, 8, worldLinesLog2, 1, 1, 0, 0,
		                  0, 0, 0),
		   GS_TEX0_1},
		  {Bilinear, GS_TEX1_1},
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {Prim(PrimTriangle, true, false, false), GS_PRIM},
		};
		SetRegisters(setup, 5);
		state = State::Other;

		const float scaleU = 1.f / WorldView::Rows, scaleV = 1.f / (1 << worldLinesLog2);
		const float offsetV = static_cast<float>(firstLine);
		*cursor++ = GifTag(count, FormatRegisterList, 3);
		*cursor++ = RegSt | (RegRgbaq << 4) | (RegXyz2 << 8);
		u64 *out = cursor;
		for (const WorldVertex *p = vertices, *end = vertices + count; p != end; p++) {
			*out++ = FloatBits(p->u * p->q * scaleU) |
			         (static_cast<u64>(FloatBits((p->v - offsetV) * p->q * scaleV)) << 32);
			*out++ = 0x80808080U | (static_cast<u64>(FloatBits(p->q)) << 32);
			*out++ = At(p->x, p->y);
		}
		if (count & 1)
			*out++ = 0; // whole quadwords only
		cursor = out;
	}

	void Ps2Gfx::Spotlight(float x, float y, float radiusX, float radiusY, float strength) {
		constexpr int Segments = 32, Strips = NumSpotlightRings - 1;
		if (!HasRoom(64 + Strips * (Segments + 1) * 6 + Strips * 2))
			return;
		// The picture is its own texture: each pixel adds itself, multiplied by its
		// alpha and the light. No pixel is drawn twice, so all read the old picture.
		const Buffer frame = GetFrame(drawBuffer);
		const u64 setup[][2] = {
		  {0, GS_TEXFLUSH},
		  {GS_SETREG_TEX0(frame.page * 32, frame.stride, GS_PSM_CT32, 10, 10, 1, 0, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {Nearest, GS_TEX1_1},
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {BlendAdd, GS_ALPHA_1},
		  {Prim(PrimTriangleStrip, true, true, false) | PrimGouraud, GS_PRIM},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));

		float sine[Segments + 1], cosine[Segments + 1];
		for (int i = 0; i <= Segments; i++) {
			const float angle = i % Segments * (6.2831853f / Segments);
			sine[i] = sinf(angle);
			cosine[i] = cosf(angle);
		}
		const u32 color = RGBA(static_cast<u32>(SpotlightColor[0] * 128.f),
		                       static_cast<u32>(SpotlightColor[1] * 128.f),
		                       static_cast<u32>(SpotlightColor[2] * 128.f), 0);
		constexpr float TextureSize = 1024.f;
		for (int strip = 0; strip < Strips; strip++) {
			// the tag resets nothing, but writing PRIM again starts a new strip
			const u64 restart[][2] = {
			  {Prim(PrimTriangleStrip, true, true, false) | PrimGouraud, GS_PRIM}};
			SetRegisters(restart, 1);
			*cursor++ = GifTag((Segments + 1) * 2, FormatRegisterList, 3);
			*cursor++ = RegSt | (RegRgbaq << 4) | (RegXyz2 << 8);
			for (int i = 0; i <= Segments; i++)
				for (int j = 0; j < 2; j++) {
					const SpotlightRing &ring = SpotlightRings[strip + j];
					const float px = x + cosine[i] * ring.radius * radiusX,
					            py = y + sine[i] * ring.radius * radiusY;
					const u32 alpha =
					  static_cast<u32>(std::min(ring.brightness * strength * 128.f, 255.f));
					*cursor++ =
					  FloatBits(px / TextureSize) |
					  (static_cast<u64>(FloatBits(py * scaleY / TextureSize)) << 32);
					*cursor++ = color | (alpha << 24) | (static_cast<u64>(FloatBits(1.f)) << 32);
					*cursor++ = At(px, py);
				}
		}
		state = State::Other;
		gifTag = nullptr;
	}

	void Ps2Gfx::Triangles(const SolidVertex *vertices, int count) {
		if (count <= 0 || !HasRoom(1024))
			return;
		// more than anyone can see is left out
		count = std::min(count, static_cast<int>(limit - cursor - 1024) / 2 / 3 * 3);

		float top = ViewH, bottom = 0.f;
		for (int i = 0; i < count; i++) {
			top = std::min(top, vertices[i].y);
			bottom = std::max(bottom, vertices[i].y);
		}

		// The first band has the vertices in its commands, and the others refer to them.
		const u64 *list = nullptr;
		int listSize = 0;
		for (int y = 0; y < gs->Height; y += bandHeight) {
			if (bottom * scaleY < y - 1 || top * scaleY > y + bandHeight + 1)
				continue;
			StartBand(y);
			if (list) {
				Reference(list, listSize);
				continue;
			}
			list = cursor;
			while (count > 0) {
				int part = std::min(count, 3 * 8192);
				count -= part;
				*cursor++ = GifTag(part, FormatRegisterList, 2);
				*cursor++ = RegRgbaq | (RegXyz2 << 4);
				u64 *out = cursor;
				for (; part > 0; part--, vertices++) {
					*out++ = vertices->color;
					*out++ = At(vertices->x, vertices->y,
					            static_cast<u32>(static_cast<int>(vertices->depth * ZMax)));
				}
				cursor = out;
			}
			listSize = (cursor - list) / 2;
		}

		const u64 whole[][2] = {
		  {GS_SETREG_SCISSOR(0, gs->Width - 1, 0, gs->Height - 1), GS_SCISSOR_1},
		};
		SetRegisters(whole, 1);
		state = State::Other;
	}

	void Ps2Gfx::StartBand(int y) {
		const u64 frame =
		  GS_SETREG_FRAME(gs->ScreenBuffer[drawBuffer] / 8192, gs->Width / 64, GS_PSM_CT32, 0);
		// A page of the depth buffer has 64x64 pixels. The buffer "starts" so far
		// before the memory it has that line `y` is the first one inside.
		const u32 depthStart = depthPage - y / 64 * (gs->Width / 64);
		const int last = std::min(y + bandHeight, gs->Height) - 1;
		const u64 setup[][2] = {
		  // clear the depth, and only that
		  {frame | (0xffffffffULL << 32), GS_FRAME_1},
		  {GS_SETREG_SCISSOR(0, gs->Width - 1, y, last), GS_SCISSOR_1},
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthStart, GS_PSMZ_16S & 15, 0), GS_ZBUF_1},
		  {Prim(PrimSprite, false, false, false), GS_PRIM},
		  {0, GS_RGBAQ},
		  {At(0.f, 0.f), GS_XYZ2},
		  {At(ViewW + 1.f, ViewH + 1.f), GS_XYZ2},
		  // then draw
		  {frame, GS_FRAME_1},
		  {DepthNearer, GS_TEST_1},
		  {Blend, GS_ALPHA_1},
		  {Prim(PrimTriangle, false, true, false), GS_PRIM},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
	}

	void Ps2Gfx::SetState(State s) {
		if (state == s)
			return;
		state = s;
		const u64 setup[][2] = {
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {Blend, GS_ALPHA_1},
		  {Prim(PrimSprite, s == State::Image, true, true), GS_PRIM},
		  {GS_SETREG_TEX0(sheetBase, SheetSize / 64, GS_PSM_T8, 8, 8, 1, 0, paletteBase,
		                  GS_PSM_CT32, 0, 0, 1),
		   GS_TEX0_1},
		  {Bilinear, GS_TEX1_1},
		};
		SetRegisters(setup, s == State::Image ? 6 : 4);
	}

	u64 *Ps2Gfx::AddSprite(State s, int words) {
		if (!HasRoom(words + 64))
			return nullptr;
		SetState(s);
		if (gifTag) {
			++*gifTag; // one more loop of the same registers
		} else {
			gifTag = cursor;
			if (s == State::Rect) {
				*cursor++ = GifTag(1, FormatRegisterList, 4);
				*cursor++ = RegRgbaq | (RegXyz2 << 4) | (RegXyz2 << 8) | (RegNop << 12);
			} else {
				*cursor++ = GifTag(1, FormatRegisterList, 6);
				*cursor++ = RegRgbaq | (RegUv << 4) | (RegXyz2 << 8) | (RegUv << 12) |
				            (RegXyz2 << 16) | (RegNop << 20);
			}
		}
		u64 *const out = cursor;
		cursor += words;
		return out;
	}

	void Ps2Gfx::Rect(float x, float y, float w, float h, uint32_t color) {
		u64 *out = AddSprite(State::Rect, 4);
		if (!out)
			return;
		out[0] = color;
		out[1] = At(Squeezed(x), y);
		out[2] = At(Squeezed(x + w), y + h);
		out[3] = 0;
	}

	void Ps2Gfx::Image(float x, float y, float w, float h, float u, float v, float uw, float vh,
	                   uint32_t color) {
		u64 *out = AddSprite(State::Image, 6);
		if (!out)
			return;
		out[0] = color;
		out[1] = Texel(u, v);
		out[2] = At(Squeezed(x), y);
		out[3] = Texel(u + uw, v + vh);
		out[4] = At(Squeezed(x + w), y + h);
		out[5] = 0;
	}

	void Ps2Gfx::ImageQuad(const float (&xy)[8], float u, float v, float uw, float vh,
	                       uint32_t color, bool additive) {
		if (!HasRoom(64))
			return;
		SetState(State::Image);
		const u64 setup[][2] = {
		  {additive ? BlendAdd : Blend, GS_ALPHA_1},
		  {Prim(PrimTriangleStrip, true, true, true), GS_PRIM},
		};
		SetRegisters(setup, 2);
		state = State::Other;
		*cursor++ = GifTag(1, FormatRegisterList, 10);
		*cursor++ = RegRgbaq | (RegUv << 4) | (RegXyz2 << 8) | (RegUv << 12) | (RegXyz2 << 16) |
		            (RegUv << 20) | (RegXyz2 << 24) | (RegUv << 28) | (RegXyz2 << 32) |
		            (RegNop << 36);
		*cursor++ = color;
		for (int i = 0; i < 4; i++) {
			*cursor++ = Texel(u + ((i & 1) ? uw : 0.f), v + ((i & 2) ? vh : 0.f));
			*cursor++ = At(Squeezed(xy[i * 2]), xy[i * 2 + 1]);
		}
		*cursor++ = 0;
	}

	void Ps2Gfx::Stretch(const Buffer &to, const Buffer &from, float offsetX, float offsetY,
	                     u32 alpha) {
		// wide shapes go in strips, to stay within the GS's page buffer
		constexpr int StripWidth = 64;
		if (!HasRoom(64 + to.width / StripWidth * 6))
			return;
		const u64 setup[][2] = {
		  {0, GS_TEXFLUSH},
		  {GS_SETREG_FRAME(to.page, to.stride, GS_PSM_CT32, 0), GS_FRAME_1},
		  {GS_SETREG_SCISSOR(0, to.width - 1, 0, to.height - 1), GS_SCISSOR_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {DepthAlways, GS_TEST_1},
		  // 1024x1024 texels, colours as they are, not beyond the edges
		  {GS_SETREG_TEX0(from.page * 32, from.stride, GS_PSM_CT32, 10, 10, 0, 1, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {GS_SETREG_CLAMP(2, 2, 0, from.width - 1, 0, from.height - 1), GS_CLAMP_1},
		  {Bilinear, GS_TEX1_1},
		  {Blend, GS_ALPHA_1},
		  {Prim(PrimSprite, true, alpha < 0x80, true), GS_PRIM},
		  {0x808080U | (alpha << 24), GS_RGBAQ},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));

		const float scaleU = static_cast<float>(from.width) / to.width;
		const u32 top = static_cast<u32>(static_cast<int>(offsetY * 16.f)) << 16;
		const u32 bottom =
		  static_cast<u32>(static_cast<int>((offsetY + from.height) * 16.f)) << 16;
		constexpr u32 Origin = 2048 * 16;
		const int strips = (to.width + StripWidth - 1) / StripWidth;
		*cursor++ = GifTag(strips, FormatRegisterList, 4);
		*cursor++ = RegUv | (RegXyz2 << 4) | (RegUv << 8) | (RegXyz2 << 12);
		for (int i = 0; i < strips; i++) {
			const int left = i * StripWidth, right = std::min(left + StripWidth, to.width);
			*cursor++ = top | static_cast<u32>(static_cast<int>((offsetX + left * scaleU) * 16.f));
			*cursor++ = (Origin + left * 16) | (Origin << 16);
			*cursor++ =
			  bottom | static_cast<u32>(static_cast<int>((offsetX + right * scaleU) * 16.f));
			*cursor++ = (Origin + right * 16) | (static_cast<u64>(Origin + to.height * 16) << 16);
		}
		state = State::Other;
		gifTag = nullptr;
	}

	void Ps2Gfx::ReturnToFrame() {
		const Buffer frame = GetFrame(drawBuffer);
		const u64 setup[][2] = {
		  {0, GS_TEXFLUSH},
		  {GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0), GS_FRAME_1},
		  {GS_SETREG_SCISSOR(0, frame.width - 1, 0, frame.height - 1), GS_SCISSOR_1},
		  {GS_SETREG_CLAMP(1, 1, 0, 0, 0, 0), GS_CLAMP_1},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
	}

	void Ps2Gfx::Glow(float strength) {
		// The world picture has been used up by now, so there is room in its place.
		// As in GLBloomFilter: halve the picture a few times, then put the small ones
		// on top of the larger ones again, which gives a wide and smooth blur.
		constexpr int Levels = 4;
		const u32 page = worldBase / 32;
		const Buffer levels[Levels] = {{page, 3, 160, 112},
		                               {page + 12, 2, 80, 56},
		                               {page + 16, 1, 40, 28},
		                               {page + 17, 1, 20, 14}};
		const Buffer frame = GetFrame(drawBuffer);

		// The filter reads 2x2 pixels at a time, so it takes a few turns to read all.
		const int columns = 2, rows = frame.height > 480 ? 3 : 2;
		const float stepY = static_cast<float>(frame.height) / levels[0].height / rows;
		int turn = 0;
		for (int i = 0; i < rows; i++)
			for (int j = 0; j < columns; j++)
				Stretch(levels[0], frame, 1.f + j * 2.f, (i + 0.5f) * stepY, 0x80 / ++turn);

		for (int i = 1; i < Levels; i++)
			Stretch(levels[i], levels[i - 1], 1.f, 1.f, 0x80);
		// how much of the smaller ones: sqrt(n / (n + 1))
		static const u32 parts[Levels] = {0, 0x5b, 0x68, 0x6f};
		for (int i = 1; i < Levels; i++)
			Stretch(levels[Levels - 1 - i], levels[Levels - i], 0.25f, 0.25f, parts[i]);

		Stretch(frame, levels[0], 0.125f, 56.f / frame.height,
		        static_cast<u32>(strength * 128.f));
		ReturnToFrame();
	}

	void Ps2Gfx::Trail(float strength) {
		Stretch(GetFrame(drawBuffer), GetFrame(drawBuffer ^ 1), 0.5f, 0.5f,
		        static_cast<u32>(strength * 128.f));
		ReturnToFrame();
	}

	void Ps2Gfx::Minimap(const uint16_t *pixels, bool changed, float x, float y) {
		constexpr int quadwords = MinimapSize * MinimapSize / 8;
		if (!HasRoom(quadwords * 2 + 64))
			return;
		if (changed)
			UploadImage(pixels, minimapBase, MinimapSize / 64, GS_PSM_CT16, MinimapSize,
			            MinimapSize, quadwords, true);
		const u64 setup[][2] = {
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {GS_SETREG_TEX0(minimapBase, MinimapSize / 64, GS_PSM_CT16, 7, 7, 0, 1, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {scaleY == 1.f && squeeze == 1.f ? Nearest : Bilinear, GS_TEX1_1},
		  {Prim(PrimSprite, true, false, true), GS_PRIM},
		  {0x80808080U, GS_RGBAQ},
		  {Texel(0.f, 0.f), GS_UV},
		  {At(Squeezed(x), y), GS_XYZ2},
		  {Texel(MinimapSize, MinimapSize), GS_UV},
		  {At(Squeezed(x + MinimapSize), y + MinimapSize), GS_XYZ2},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
		state = State::Other;
	}
} // namespace ps2
