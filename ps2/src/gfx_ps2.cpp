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

#include "bricks.h"
#include "grass.h"
#include "water.h"
#include "vu_layout.h"
#include "vu_program.h"

extern "C" {
extern const u64 vu_program[], vu_program_end[];
}

namespace ps2 {
	namespace {
		// GIF tags: a list of vertices, plain image data, or register writes
		constexpr u64 FormatPacked = 0, FormatRegisterList = 1, FormatImage = 2;
		constexpr u64 RegPrim = 0, RegRgbaq = 1, RegSt = 2, RegUv = 3, RegXyzf2 = 4, RegXyz2 = 5, RegAd = 14,
		              RegNop = 15;
		constexpr u64 PrimTriangle = 3, PrimTriangleStrip = 4, PrimTriangleFan = 5, PrimSprite = 6;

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
		constexpr u64 DmaContinue = 1, DmaNext = 2, DmaReference = 3, DmaCall = 5, DmaReturn = 6,
		              DmaEnd = 7;

		// commands for VIF1, which stands between the DMA controller, VU1, and the GS
		constexpr u32 VifNop = 0, VifFlushE = 0x10U << 24, VifFlush = 0x11U << 24;
		constexpr u32 VifCycle = (1U << 24) | 0x101U; // write everything that comes
		constexpr u32 VifBase(u32 address) { return (3U << 24) | address; }
		constexpr u32 VifOffset(u32 size) { return (2U << 24) | size; }
		/** Starts the program, once it is done with the last batch. */
		constexpr u32 VifCall(u32 entry) { return (0x14U << 24) | entry; }
		constexpr u32 VifProgram(u32 address, u32 count) {
			return (0x4aU << 24) | ((count & 255U) << 16) | address;
		}
		/** Data for the GS. */
		constexpr u32 VifDirect(u32 quadwords) { return (0x50U << 24) | quadwords; }
		/** Puts `count` vectors into VU1's memory, of floats or words. */
		constexpr u32 VifUnpack(u32 address, u32 count) {
			return (0x6cU << 24) | ((count & 255U) << 16) | address;
		}
		constexpr u32 InBuffer = 1U << 15;
		/** The same for vectors of bytes. */
		constexpr u32 VifUnpackBytes(u32 address, u32 count) {
			return (0x6eU << 24) | ((count & 255U) << 16) | (1U << 14) | address;
		}

		constexpr u64 Blend = GS_SETREG_ALPHA(0, 1, 0, 1, 0);    // towards the new colour
		constexpr u64 BlendAdd = GS_SETREG_ALPHA(0, 2, 0, 1, 0); // on top of the old one
		constexpr u64 DepthAlways = GS_SETREG_TEST(0, 0, 0, 0, 0, 0, 1, 1);
		constexpr u64 DepthNearer = GS_SETREG_TEST(0, 0, 0, 0, 0, 0, 1, 2);
		/** The same, but the first one stays if both are at the same place. */
		constexpr u64 DepthNearerFirst = GS_SETREG_TEST(0, 0, 0, 0, 0, 0, 1, 3);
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
			// 14 bits each, so 1024 is just too much
			const auto fixed = [](float f) {
				return static_cast<u32>(std::min(static_cast<int>(f * 16.f), 0x3fff));
			};
			return fixed(u) | (fixed(v) << 16);
		}
		/**
		 * What reads a pixel of the frame to write it to the same place is this much further right
		 * and down than the texels. The GS then looks a quarter into the texel, and an emulator
		 * that goes by the middle of a pixel three quarters. Without it, that one looks at the
		 * edge and may take the next texel.
		 */
		constexpr float SameTexel = 0.25f;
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

		inline float Seconds(u32 ticks) { return static_cast<float>(ticks) / kBUSCLK; }

		void WaitForDma() {
			while (*R_EE_D1_CHCR & 0x100) {
			}
		}
	} // namespace

	Ps2Gfx::Ps2Gfx(Settings::Video video) {
		gs = gsKit_init_global();
		gs->Width = static_cast<int>(ViewW);
		gs->PSM = GS_PSM_CT32;
		gs->PSMZ = GS_PSMZ_16S;
		gs->ZBuffering = GS_SETTING_OFF;
		gs->DoubleBuffering = GS_SETTING_ON;

		dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF,
		            D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
		dmaKit_chan_init(DMA_CHANNEL_GIF);
		SetMode(video);
		SendProgram();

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
				// every pixel sideways. Even so, they leave only 1/10 of it, and the
				// scene has to be drawn in bands with a small depth buffer.
				gs->Mode = GS_MODE_DTV_720P;
				height = 720;
				break;
		}
		gs->Height = height;
		scaleY = height / ViewH;
		gsKit_init_screen(gs);

		// VRAM has 512 pages of 8 KiB, 64x32 pixels each. The two pictures come first.
		const u32 framePages = gs->Width / 64 * ((height + 31) / 32);
		gs->ScreenBuffer[0] = 0;
		gs->ScreenBuffer[1] = framePages * 8192;
		depthPage = framePages * 2;
		// the sheet (8 pages), the minimap (4), and the palette at the end
		sheetBase = (512 - 13) * 32;
		minimapBase = (512 - 5) * 32;
		paletteBase = (512 - 1) * 32;
		if (height <= 448) {
			// 16 bits of depth for each pixel, and a third picture
			bandHeight = height;
			spareBase = sampleBase = (depthPage + framePages / 2) * 32;
			spareLinesLog2 = 10;
		} else {
			// 39 pages are left, which is enough for the depth of 640x192 pixels
			bandHeight = 192;
			sampleBase = 0;
			spareBase = depthPage * 32;
			spareLinesLog2 = 8;
		}

		// the display starts out on buffer 0
		drawBuffer = 1;
		*GS_CSR = 2;
	}

#pragma mark - Packets

	inline u64 Ps2Gfx::At(float x, float y, u32 z) const { return Position(x, y * scaleY, z); }

	void Ps2Gfx::Tag(u64 id, int quadwords, const void *address, u32 first, u32 second) {
		*cursor++ = DmaTag(quadwords, id, reinterpret_cast<u32>(address));
		*cursor++ = first | (static_cast<u64>(second) << 32);
	}

	void Ps2Gfx::OpenDma() {
		dmaTag = cursor;
		cursor += 2;
		gifTag = nullptr;
	}

	void Ps2Gfx::CloseDma() {
		const u32 quadwords = (cursor - dmaTag) / 2 - 1;
		dmaTag[0] = DmaTag(quadwords, DmaContinue, 0);
		// VU1 has to be done with what came before
		dmaTag[1] =
		  VifFlush | (static_cast<u64>(quadwords ? VifDirect(quadwords) : VifNop) << 32);
	}

	void Ps2Gfx::Reference(const void *data, int quadwords) {
		CloseDma();
		// This may be in the middle of something, so there is nothing to wait for.
		Tag(DmaReference, quadwords, data, VifNop, VifDirect(quadwords));
		OpenDma();
	}

	void Ps2Gfx::SendProgram() {
		const int size = vu_program_end - vu_program; // instructions
		static u64 chain[32] __attribute__((aligned(64)));
		cursor = chain;
		for (int at = 0; at < size; at += 256) {
			const int part = std::min(size - at, 256);
			Tag(DmaReference, (part + 1) / 2, vu_program + at, VifFlushE, VifProgram(at, part));
		}
		// Every face is a strip of four corners, and the first two do not make a triangle.
		// VU1 leaves the bits that say so as they are here.
		static u32 strips[VuLayout::MaxFaces * 5][4] __attribute__((aligned(64)));
		for (int i = 0; i < VuLayout::MaxFaces; i++)
			strips[i * 5 + 1][3] = strips[i * 5 + 2][3] = 0x8000;
		Tag(DmaContinue, 0, nullptr, VifNop, VifCycle);
		for (int i = 0; i < 2; i++)
			Tag(DmaReference, VuLayout::MaxFaces * 5, strips, VifNop,
			    VifUnpack(VuLayout::Buffers + i * VuLayout::BufferSize + VuLayout::OutTag + 1,
			              VuLayout::MaxFaces * 5));
		Tag(DmaEnd, 0, nullptr, VifNop, VifNop);
		FlushCache(0);
		WaitForDma();
		*R_EE_D1_QWC = 0;
		*R_EE_D1_TADR = reinterpret_cast<u32>(chain);
		asm volatile("sync.l");
		*R_EE_D1_CHCR = 0x145;
		asm volatile("sync.l");
		WaitForDma();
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
		CloseDma();
		dmaTag[0] |= DmaTag(0, DmaEnd, 0);

		const u32 start = static_cast<u32>(GetTimerSystemTime());
		bool drawn = false;
		while (flipPending) {
			// the buffer to draw to is still being shown, or its frame being drawn
			if (!drawn && (*GS_CSR & 2)) {
				drawn = true;
				drawTime = Seconds(static_cast<u32>(GetTimerSystemTime()) - drawStart);
			}
		}
		if (!drawn)
			drawTime = Seconds(static_cast<u32>(GetTimerSystemTime()) - drawStart);
		WaitForDma();
		waitTime = Seconds(static_cast<u32>(GetTimerSystemTime()) - start);

		FlushCache(0); // write everything back to memory
		*GS_CSR = 2;   // forget the last FINISH
		nextDisplay = (gs->ScreenBuffer[drawBuffer] / 8192) | ((gs->Width / 64) << 9) |
		              (GS_PSM_CT32 << 15);
		*R_EE_D1_QWC = 0;
		*R_EE_D1_TADR = reinterpret_cast<u32>(packets[packetIndex]);
		drawStart = static_cast<u32>(GetTimerSystemTime());
		flipPending = true;
		asm volatile("sync.l");
		*R_EE_D1_CHCR = 0x145; // from memory, chain mode with commands in the tags, start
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

	void Ps2Gfx::Blocks(const BlockScene &scene, float top, float bottom) {
		const auto word = [this](u32 a, u32 b, u32 c, u32 d) {
			*cursor++ = a | (static_cast<u64>(b) << 32);
			*cursor++ = c | (static_cast<u64>(d) << 32);
		};
		const Atmosphere::Seen *const tables[3] = {scene.atmosphere->sides, scene.atmosphere->ground,
		                                           scene.atmosphere->water};
		u32 pending = VifNop;
		int kind = -1;
		for (const BlockBatch *batch = scene.batches, *end = batch + scene.count; batch != end;
		     batch++) {
			if (batch->bottom < top || batch->top > bottom)
				continue;

			const int wanted =
			  batch->side == BlockSide::Water ? 2 : batch->side == BlockSide::Top ? 1 : 0;
			if (wanted != kind) {
				// The next table can only replace the last one when nobody uses it.
				constexpr int Size = VuLayout::TableSize, Kinds = VuLayout::NumKinds;
				static_assert(+Size == +Atmosphere::TableSize && +Kinds == +BlockScene::NumWaves &&
				                +Kinds == +FaceSize::NumSizes &&
				                VuLayout::Kinds == VuLayout::Table + VuLayout::TableSize,
				              "different tables");
				if (!HasRoom((Size + Kinds) * 2 + 16))
					break;
				kind = wanted;
				Tag(DmaContinue, 0, nullptr, pending, VifNop);
				pending = VifNop;
				Tag(DmaContinue, Size + Kinds, nullptr, VifFlushE,
				    VifUnpack(VuLayout::Table, Size + Kinds));
				std::memcpy(cursor, tables[kind], Size * 16);
				cursor += Size * 2;
				for (int i = 0; i < Kinds; i++) {
					const FaceSize::Extra more = kind == 2 ? WaterSize::More(i) : FaceSize::More(i);
					word(FloatBits(more.x), FloatBits(more.y), FloatBits(more.z),
					     kind == 2 ? scene.waves[i] : 0);
				}
			}

			const FaceCorners c(batch->side, batch->x, batch->y, batch->spread);
			const bool along = batch->side == BlockSide::North || batch->side == BlockSide::South;
			const u32 entry = VifCall(batch->near ? (along ? VuNearAlong : VuNearWide)
			                                      : (along ? VuAlong : VuWide));
			for (int first = 0; first < batch->count; first += VuLayout::MaxFaces) {
				if (!HasRoom(64))
					break;
				const int count = std::min<int>(batch->count - first, VuLayout::MaxFaces);
				Tag(DmaContinue, 2, nullptr, pending, VifUnpack(VuLayout::Header, 2) | InBuffer);
				word(FloatBits(c.first[0]), FloatBits(c.first[1]), FloatBits(c.first[2]), count);
				word(FloatBits(c.last[0]), FloatBits(c.last[1]), FloatBits(c.last[2]), 0);
				Tag(DmaReference, (count + 1) / 2, batch->faces + first, VifNop,
				    VifUnpackBytes(VuLayout::Input, count * 2) | InBuffer);
				pending = entry;
			}
		}
		Tag(DmaContinue, 0, nullptr, pending, VifFlush);
	}

	void Ps2Gfx::List(const SolidVertex *vertices, int count) {
		// more than anyone can see is left out
		count = std::min(count, static_cast<int>(limit - cursor - 1024) / 2 / 3 * 3);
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
	}

	void Ps2Gfx::Project(float right, float down, float ahead, float depth, float *out) const {
		// The GS counts pixels from 0 to 4095, and VU1 sets everything up so that the
		// picture is somewhere in the middle. See also `Position`.
		out[0] = right * sceneScaleX + ahead * (2048.f + ViewW * 0.5f - 0.5f);
		out[1] = down * sceneScaleY + ahead * (2048.f + gs->Height * 0.5f - 0.5f);
		out[2] = depth;
		out[3] = ahead;
	}

	void Ps2Gfx::Models(const Solids &solids) {
		// As in `Project`: what right, down and ahead become, and then the depth.
		const float picture[4][4] __attribute__((aligned(16))) = {
		  {sceneScaleX, 0.f, 0.f, 0.f},
		  {0.f, sceneScaleY, 0.f, 0.f},
		  {2048.f + ViewW * 0.5f - 0.5f, 2048.f + gs->Height * 0.5f - 0.5f, 0.f, 1.f},
		  {0.f, 0.f, ZMax, 0.f}};
		// VU0 has this in vf5 to vf8, and the last place like that in vf1 to vf4.
		asm volatile("lqc2     $vf5, 0x00(%0)\n"
		             "lqc2     $vf6, 0x10(%0)\n"
		             "lqc2     $vf7, 0x20(%0)\n"
		             "lqc2     $vf8, 0x30(%0)\n"
		             :
		             : "r"(picture)
		             : "memory");
		constexpr u64 Registers =
		  RegRgbaq | (RegXyzf2 << 4) | (RegXyzf2 << 8) | (RegXyzf2 << 12) | (RegXyzf2 << 16);
		int place = -1;
		u32 pending = VifNop;
		for (const ModelBatch *batch = solids.batches, *end = batch + solids.batchCount; batch != end;
		     batch++) {
			if (batch->place != place) {
				place = batch->place;
				asm volatile("lqc2     $vf1, 0x00(%0)\n"
				             "lqc2     $vf2, 0x10(%0)\n"
				             "lqc2     $vf3, 0x20(%0)\n"
				             "lqc2     $vf4, 0x30(%0)\n"
				             "vmulax.xyzw  $ACC, $vf5, $vf1x\n"
				             "vmadday.xyzw $ACC, $vf6, $vf1y\n"
				             "vmaddz.xyzw  $vf1, $vf7, $vf1z\n"
				             "vmulax.xyzw  $ACC, $vf5, $vf2x\n"
				             "vmadday.xyzw $ACC, $vf6, $vf2y\n"
				             "vmaddz.xyzw  $vf2, $vf7, $vf2z\n"
				             "vmulax.xyzw  $ACC, $vf5, $vf3x\n"
				             "vmadday.xyzw $ACC, $vf6, $vf3y\n"
				             "vmaddz.xyzw  $vf3, $vf7, $vf3z\n"
				             "vmulax.xyzw  $ACC, $vf5, $vf4x\n"
				             "vmadday.xyzw $ACC, $vf6, $vf4y\n"
				             "vmaddaz.xyzw $ACC, $vf7, $vf4z\n"
				             "vmaddw.xyzw  $vf4, $vf8, $vf4w\n"
				             :
				             : "r"(&solids.places[place])
				             : "memory");
			}
			const bool flat = batch->axis == 2;
			u32 bits;
			std::memcpy(&bits, &batch->spread, 4);
			const u64 spreadX = flat ? bits : 0, spreadZ = flat ? 0 : bits, spreadY = bits;
			constexpr u64 Minus = 0x80000000U;
			const u64 tag = GifTag(0, FormatPacked, 5) | (1ULL << 46) |
			                (Prim(PrimTriangleStrip, false, batch->alpha < 128.f, false) << 47);

			for (int first = 0; first < batch->count; first += VuLayout::MaxModelFaces) {
				if (!HasRoom(256))
					break;
				const int count = std::min<int>(batch->count - first, VuLayout::MaxModelFaces);
				// matrix, corners, light, custom colour, fog, tag
				constexpr int Size = VuLayout::ModelHeaderSize;
				Tag(DmaContinue, Size, nullptr, pending,
				    VifUnpack(VuLayout::ModelHeader, Size) | InBuffer);
				if (batch->axis == 1)
					asm volatile("sqc2     $vf2, 0x00(%0)\n"
					             "sqc2     $vf1, 0x10(%0)\n"
					             :
					             : "r"(cursor)
					             : "memory");
				else
					asm volatile("sqc2     $vf1, 0x00(%0)\n"
					             "sqc2     $vf2, 0x10(%0)\n"
					             :
					             : "r"(cursor)
					             : "memory");
				asm volatile("lq       $8, 0x00(%1)\n"
				             "sqc2     $vf3, 0x20(%0)\n"
				             "lq       $9, 0x10(%1)\n"
				             "sqc2     $vf4, 0x30(%0)\n"
				             "lq       $10, 0x20(%1)\n"
				             "sq       $8, 0x60(%0)\n"
				             "sq       $9, 0x70(%0)\n"
				             "sq       $10, 0x80(%0)\n"
				             :
				             : "r"(cursor), "r"(batch)
				             : "$8", "$9", "$10", "memory");
				cursor[8] = (spreadX ^ Minus) | ((spreadY ^ Minus) << 32);
				cursor[9] = (spreadZ ^ Minus) | (static_cast<u64>(count) << 32);
				cursor[10] = spreadX | (spreadY << 32);
				cursor[11] = spreadZ;
				cursor[18] = tag;
				cursor[19] = Registers;
				cursor += Size * 2;
				const int quadwords = count * 3 / 4;
				const u32 unpack = VifUnpackBytes(VuLayout::ModelInput, count * 3) | InBuffer;
				if (batch->brief) {
					Tag(DmaContinue, quadwords, nullptr, VifNop, unpack);
					std::memcpy(cursor, batch->faces + first, quadwords * 16);
					cursor += quadwords * 2;
				} else {
					Tag(DmaReference, quadwords, batch->faces + first, VifNop, unpack);
				}
				pending = VifCall(VuModel);
			}
		}
		Tag(DmaContinue, 0, nullptr, pending, VifFlush);
	}

	void Ps2Gfx::Dots(const Dot *dots, int count, const BlockScene &scene) {
		const DotView view(scene.cam, *scene.atmosphere, ViewW, static_cast<float>(gs->Height), 2047.5f,
		                   ZMax * WorldDepth, ZMax);
		const u64 blended[][2] = {{Prim(PrimSprite, false, true, false), GS_PRIM}};
		SetRegisters(blended, 1);
		constexpr u64 RegNothing = 15;
		u64 *const tag = cursor;
		cursor += 2;
		const int shown = view.Draw(dots, count, cursor);
		tag[0] = GifTag(shown, FormatRegisterList, 4);
		tag[1] = RegRgbaq | (RegNothing << 4) | (RegXyz2 << 8) | (RegXyz2 << 12);
		cursor += shown * 4;
	}

	void Ps2Gfx::Bricks(const Brick *bricks, int count, const BlockScene &scene) {
		const BrickView view(scene.cam, *scene.atmosphere, ViewW, static_cast<float>(gs->Height),
		                     2047.5f, ZMax * WorldDepth, ZMax);
		u64 *const tag = cursor;
		cursor += 2;
		// each one starts a new fan
		const int shown =
		  view.Draw(bricks, count, Prim(PrimTriangleFan, false, true, false), cursor);
		tag[0] = GifTag(shown, FormatRegisterList, BrickView::Words);
		tag[1] = RegPrim | (RegRgbaq << 4) | (RegXyz2 << 8) | (RegXyz2 << 12) | (RegXyz2 << 16) |
		         (RegXyz2 << 20) | (RegRgbaq << 24) | (RegXyz2 << 28) | (RegXyz2 << 32) |
		         (RegRgbaq << 36) | (RegXyz2 << 40) | (RegXyz2 << 44);
		cursor += shown * BrickView::Words;
	}

	void Ps2Gfx::Water(const BlockScene &scene) {
		const WaterView view(*scene.water, scene.cam, *scene.atmosphere, ViewW,
		                     static_cast<float>(gs->Height), 2047.5f, ZMax * WorldDepth);
		// each one starts a new strip
		const WaterView::Head head = {{GifTag(1, FormatRegisterList, 2), RegPrim | (RegNop << 4),
		                               Prim(PrimTriangleStrip, false, true, false), 0,
		                               GifTag(0, FormatRegisterList, 2), RegRgbaq | (RegXyz2 << 4)}};
		// at most half of what is left, because other things matter more
		cursor = view.Draw(head, cursor, cursor + (limit - cursor) / 2);
	}

	void Ps2Gfx::Blades(const BlockScene &scene) {
		const GrassView view(scene.cam, *scene.atmosphere, ViewW, static_cast<float>(gs->Height),
		                     2047.5f, ZMax * WorldDepth);
		// At night, light falls on the blocks behind it, and so on the grass. It has no depth then.
		const bool night = scene.atmosphere->IsNight();
		const u64 smooth[][2] = {
		  {Prim(PrimTriangle, false, false, false) | PrimGouraud, GS_PRIM},
		  {DepthNearerFirst | (night ? GS_SETREG_TEST(1, 0, 0, 1, 0, 0, 0, 0) : 0), GS_TEST_1}};
		SetRegisters(smooth, 2);
		u64 *const tag = cursor;
		cursor += 2;
		const int shown = view.Draw(*scene.grass, cursor, (limit - cursor) / 2 / GrassView::Words);
		tag[0] = GifTag(shown, FormatRegisterList, GrassView::Words);
		tag[1] = RegRgbaq | (RegXyz2 << 4) | (RegXyz2 << 8) | (RegRgbaq << 12) | (RegXyz2 << 16);
		cursor += shown * GrassView::Words;
		// the last 16 bytes have to be whole
		cursor += (cursor - tag) & 1;
		const u64 usual[][2] = {{DepthNearerFirst, GS_TEST_1}};
		SetRegisters(usual, 1);
	}

	const void *Ps2Gfx::AddSolids(const Solids &solids, const BlockScene *scene, bool mixed) {
		CloseDma();
		const void *const list = cursor;
		if (scene && (scene->water || scene->grass)) {
			OpenDma();
			if (scene->water)
				Water(*scene);
			if (scene->grass)
				Blades(*scene);
			CloseDma();
		}
		if (solids.batchCount > 0)
			Models(solids);
		OpenDma();
		if (solids.vertexCount > 0) {
			const u64 blended[][2] = {{Prim(PrimTriangle, false, mixed, false), GS_PRIM}};
			SetRegisters(blended, 1);
			List(solids.vertices, solids.vertexCount);
		}
		// more than anyone can see is left out
		const auto roomFor = [this](int count, int words) {
			return std::min(count, static_cast<int>(limit - cursor - 1024) / words);
		};
		if (scene) {
			const int bricks = roomFor(solids.brickCount, BrickView::Words);
			if (bricks > 0)
				Bricks(solids.bricks, bricks, *scene);
			const int dots = roomFor(solids.dotCount, 4);
			if (dots > 0)
				Dots(solids.dots, dots, *scene);
		}
		CloseDma();
		Tag(DmaReturn, 0, nullptr, VifNop, VifNop);
		return list;
	}

	void Ps2Gfx::Scene(const BlockScene &scene, const Solids &solids) {
		// what comes after the lists, with the most samples and bands
		constexpr int WordsToDraw = 4096;
		if (!HasRoom(4096 + WordsToDraw))
			return;
		limit -= WordsToDraw;
		numFaces = 0;
		for (int i = 0; i < scene.count; i++)
			numFaces += scene.batches[i].count;

		// --- what VU1 needs to know -------------------------------------------------------
		CloseDma();
		const Camera &cam = scene.cam;
		sceneScaleX = ViewW * 0.5f / cam.tanX;
		sceneScaleY = gs->Height * 0.5f / cam.tanY;
		float memory[VuLayout::Table][4] __attribute__((aligned(16))) = {};
		// `Camera::Turn`
		Project(-cam.sinYaw, -cam.cosYaw * cam.sinPitch, cam.cosYaw * cam.cosPitch, 0.f, memory[0]);
		Project(cam.cosYaw, -cam.sinYaw * cam.sinPitch, cam.sinYaw * cam.cosPitch, 0.f, memory[1]);
		Project(0.f, cam.cosPitch, cam.sinPitch, 0.f, memory[2]);
		for (int i = 0; i < 4; i++) {
			// the faces are already where they are from the eye, but not their height
			memory[3][i] = -memory[2][i] * cam.z;
			memory[VuLayout::ClipA][i] = i < 2 ? 1.f : 0.f;
		}
		memory[3][2] = ZMax * WorldDepth;
		const spades::IntVector3 fog = scene.atmosphere->fogColor;
		float *const constants[4] = {memory[VuLayout::Fog], memory[VuLayout::Misc],
		                             memory[VuLayout::ClipB], memory[VuLayout::ClipC]};
		constants[0][0] = fog.x;
		constants[0][1] = fog.y;
		constants[0][2] = fog.z;
		constants[1][0] = scene.atmosphere->stepsPerBlock * 0.5f;
		constants[1][1] = Atmosphere::Steps;
		// these are `NeedsClipping`
		constants[2][0] = 2048.f + ViewW * 0.5f - 0.5f;
		constants[2][1] = 2048.f + gs->Height * 0.5f - 0.5f;
		constants[2][2] = constants[2][3] = constants[3][2] = GuardBand;
		const u64 tag[2] = {
		  GifTag(0, FormatPacked, 5) | (1ULL << 46) | (Prim(PrimTriangleStrip, false, false, false) << 47),
		  RegRgbaq | (RegXyzf2 << 4) | (RegXyzf2 << 8) | (RegXyzf2 << 12) | (RegXyzf2 << 16)};
		std::memcpy(memory[VuLayout::Tag], tag, 16);
		Tag(DmaContinue, 0, nullptr, VifFlush, VifCycle);
		Tag(DmaContinue, 0, nullptr, VifBase(VuLayout::Buffers), VifOffset(VuLayout::BufferSize));
		Tag(DmaContinue, VuLayout::Table, nullptr, VifNop, VifUnpack(0, VuLayout::Table));
		std::memcpy(cursor, memory, sizeof(memory));
		cursor += sizeof(memory) / 8;

		// --- the lists, which are used for every sample -------------------------------------
		constexpr int MaxBands = 4;
		const void *blocks[MaxBands];
		u64 *jump = cursor;
		cursor += 2;
		const int bands = (gs->Height + bandHeight - 1) / bandHeight;
		for (int i = 0; i < bands; i++) {
			blocks[i] = cursor;
			// a row more for the samples
			Blocks(scene, i * bandHeight / scaleY - 2.f, (i + 1) * bandHeight / scaleY + 2.f);
			OpenDma();
			const u64 plain[][2] = {{DepthNearer, GS_TEST_1},
			                        {Prim(PrimTriangle, false, false, false), GS_PRIM}};
			SetRegisters(plain, 2);
			List(scene.nearFaces, scene.nearCount);
			CloseDma();
			Tag(DmaReturn, 0, nullptr, VifNop, VifNop);
		}
		// At night, models have an alpha of their own, for the flashlight.
		const bool night = scene.atmosphere->IsNight();
		Solids others = solids;
		const void *modelList = nullptr;
		if (night) {
			const Solids models = {solids.places, solids.batches, solids.batchCount, solids.vertices,
			                       solids.vertexCount, nullptr, 0, nullptr, 0};
			OpenDma();
			modelList = AddSolids(models, nullptr, false);
			others.batchCount = others.vertexCount = 0;
		}
		OpenDma();
		const void *const solidList = AddSolids(others, &scene);
		std::swap(cursor, jump);
		Tag(DmaNext, 0, jump, VifNop, VifNop);
		cursor = jump;

		// --- now draw ---------------------------------------------------------------------------
		limit += WordsToDraw;
		const int numSamples = GetSamples();
		const Buffer frame = GetFrame(drawBuffer);
		Buffer extra = frame;
		extra.page = sampleBase / 32;
		OpenDma();
		for (int sample = 0; sample < numSamples; sample++) {
			const Buffer &target = sample ? extra : frame;
			const u64 screen = GS_SETREG_FRAME(target.page, target.stride, GS_PSM_CT32, 0);
			const int8_t *const offset = SampleOffsets[numSamples - 1][sample];
			for (int i = 0; i < bands; i++) {
				const int y = i * bandHeight, last = std::min(y + bandHeight, gs->Height) - 1;
				// as in `StartBand`
				const u32 depthStart = depthPage - y / 64 * (gs->Width / 64);
				const u64 setup[][2] = {
				  {screen, GS_FRAME_1},
				  {GS_SETREG_SCISSOR(0, gs->Width - 1, y, last), GS_SCISSOR_1},
				  {GS_SETREG_XYOFFSET(2048 * 16, 2048 * 16), GS_XYOFFSET_1},
				  {GS_SETREG_ZBUF(depthStart, GS_PSMZ_16S & 15, 0), GS_ZBUF_1},
				  {DepthAlways, GS_TEST_1},
				  {Prim(PrimSprite, false, false, false), GS_PRIM},
				  // the sky is black at night, and then the edges in front of it get their light
				  {RGBA(fog.x, fog.y, fog.z, night ? 0x80 : 0), GS_RGBAQ},
				  {At(0.f, 0.f), GS_XYZ2},
				  {At(ViewW + 1.f, ViewH + 1.f), GS_XYZ2},
				  {GS_SETREG_XYOFFSET(2048 * 16 - offset[0], 2048 * 16 - offset[1]), GS_XYOFFSET_1},
				  {DepthNearerFirst, GS_TEST_1},
				};
				SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
				CloseDma();
				Tag(DmaCall, 0, blocks[i], VifNop, VifNop);
				if (modelList)
					Tag(DmaCall, 0, modelList, VifNop, VifNop);
				OpenDma();
				// Models do not change the alpha, so the flashlight treats them like what
				// is behind them.
				const u64 masked[][2] = {{screen | (0xff000000ULL << 32), GS_FRAME_1},
				                         {Blend, GS_ALPHA_1}};
				SetRegisters(masked, 2);
				CloseDma();
				Tag(DmaCall, 0, solidList, VifNop, VifNop);
				OpenDma();
			}
			const u64 straight[][2] = {
			  {GS_SETREG_XYOFFSET(2048 * 16, 2048 * 16), GS_XYOFFSET_1}};
			SetRegisters(straight, 1);
			if (sample)
				Stretch(frame, extra, 0.5f, 0.5f, 0x80 / (sample + 1));
		}
		ReturnToFrame();
	}

	void Ps2Gfx::Picture(const uint32_t *pixels, int lines, const PictureVertex *vertices,
	                     int count) {
		const int capacity = 1 << spareLinesLog2;
		if (lines <= capacity) {
			PicturePart(pixels, 0, lines, vertices, count);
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
			PicturePart(pixels + first * PictureWidth, first, capacity, vertices + i, end - i);
		}
	}

	void Ps2Gfx::PicturePart(const uint32_t *pixels, int firstLine, int lines,
	                         const PictureVertex *vertices, int count) {
		if (count <= 0 || !HasRoom(count * 3 + 64))
			return;
		UploadImage(pixels, spareBase, PictureWidth / 64, GS_PSM_CT32, PictureWidth, lines,
		            lines * (PictureWidth / 4), false);
		const u64 setup[][2] = {
		  // 256 texels wide, colours and alpha as they are
		  {GS_SETREG_TEX0(spareBase, PictureWidth / 64, GS_PSM_CT32, 8, spareLinesLog2, 1, 1, 0, 0,
		                  0, 0, 0),
		   GS_TEX0_1},
		  {Blend, GS_ALPHA_1},
		  {Bilinear, GS_TEX1_1},
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {Prim(PrimTriangle, true, true, true), GS_PRIM},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
		state = State::Other;

		*cursor++ = GifTag(count, FormatRegisterList, 3);
		*cursor++ = RegUv | (RegRgbaq << 4) | (RegXyz2 << 8);
		u64 *out = cursor;
		for (const PictureVertex *p = vertices, *end = vertices + count; p != end; p++) {
			*out++ = Texel(p->u, p->v - firstLine);
			*out++ = 0x80808080U;
			*out++ = At(p->x, p->y);
		}
		if (count & 1)
			*out++ = 0; // whole quadwords only
		cursor = out;
	}

	void Ps2Gfx::ReadFrame(u64 test, u64 blend, u64 prim) {
		const Buffer frame = GetFrame(drawBuffer);
		const u64 setup[][2] = {
		  {0, GS_TEXFLUSH},
		  {GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0) | (0xff000000ULL << 32),
		   GS_FRAME_1},
		  {GS_SETREG_TEX0(frame.page * 32, frame.stride, GS_PSM_CT32, 10, 10, 1, 0, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {Nearest, GS_TEX1_1},
		  {test, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {blend, GS_ALPHA_1},
		  {Prim(prim, true, true, false) | PrimGouraud, GS_PRIM},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
		state = State::Other;
	}

	u64 Ps2Gfx::FrameTexel(float x, float y, int firstLine) const {
		constexpr float TextureSize = 1024.f;
		return FloatBits((x - SameTexel) / TextureSize) |
		       (static_cast<u64>(FloatBits((y * scaleY - firstLine - SameTexel) / TextureSize))
		        << 32);
	}

	void Ps2Gfx::Shine(const SolidVertex *vertices, int count) {
		constexpr int MostVertices = 32766, StripWidth = 64; // of one GIF tag, and whole triangles
		count = std::min(count, +MostVertices);
		if (count <= 0 || !HasRoom(256 + count * 6))
			return;
		float left = ViewW, top = ViewH, right = 0.f, bottom = 0.f;
		for (const SolidVertex *v = vertices, *end = vertices + count; v != end; v++) {
			left = std::min(left, v->x);
			top = std::min(top, v->y);
			right = std::max(right, v->x);
			bottom = std::max(bottom, v->y);
		}
		const Buffer frame = GetFrame(drawBuffer);
		const int firstX = static_cast<int>(std::max(left, 0.f)) / StripWidth * StripWidth,
		          lastX = static_cast<int>(ceilf(std::min(right, ViewW)));
		const int firstY = static_cast<int>(std::max(top, 0.f) * scaleY),
		          lastY = std::min(static_cast<int>(ceilf(bottom * scaleY)), frame.height);
		if (firstX >= lastX || firstY >= lastY)
			return;

		// The sky has no alpha, but every block a little. The highest bit of it tells them apart
		// from here on.
		ReadFrame(DepthAlways | GS_SETREG_TEST(1, 5, 0x80 + 6, 0, 0, 0, 0, 0), Blend, PrimSprite);
		const u64 mark[][2] = {
		  {GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0) | (0x00ffffffULL << 32),
		   GS_FRAME_1},
		  {GS_SETREG_TEX0(frame.page * 32, frame.stride, GS_PSM_CT32, 10, 10, 1, 2, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {Prim(PrimSprite, true, false, true), GS_PRIM},
		  {0x80808080U, GS_RGBAQ},
		};
		SetRegisters(mark, sizeof(mark) / sizeof(mark[0]));
		*cursor++ = GifTag((lastX - firstX + StripWidth - 1) / StripWidth, FormatRegisterList, 4);
		*cursor++ = RegUv | (RegXyz2 << 4) | (RegUv << 8) | (RegXyz2 << 12);
		for (int x = firstX; x < lastX; x += StripWidth)
			for (int end = 0; end < 2; end++) {
				const float px = static_cast<float>(x + end * StripWidth),
				            py = static_cast<float>(end ? lastY : firstY);
				*cursor++ = Texel(px, py);
				*cursor++ = Position(px + SameTexel, py + SameTexel);
			}

		// Lights lie on top of each other, so they cannot read the picture as a texture. The GS
		// can only multiply what is there with an alpha, which makes it one color at a time.
		const u64 lit = GS_SETREG_TEST(0, 0, 0, 0, 1, 1, 0, 0) |
		                (CanHideLight() ? DepthNearer : DepthAlways);
		for (int part = 0; part < 24; part += 8) {
			const u64 setup[][2] = {
			  {GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0) |
			     (static_cast<u64>(~(0xffU << part)) << 32),
			   GS_FRAME_1},
			  {lit, GS_TEST_1},
			  {GS_SETREG_ALPHA(1, 2, 0, 1, 0), GS_ALPHA_1},
			  {Prim(PrimTriangle, false, true, false) | PrimGouraud, GS_PRIM},
			};
			SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
			*cursor++ = GifTag(count, FormatRegisterList, 2);
			*cursor++ = RegRgbaq | (RegXyz2 << 4);
			u64 *out = cursor;
			for (const SolidVertex *v = vertices, *end = vertices + count; v != end; v++) {
				*out++ = static_cast<u64>((v->color >> part) & 255U) << 24;
				*out++ = At(v->x, v->y, static_cast<u32>(v->depth * ZMax));
			}
			cursor = out;
		}
		ReturnToFrame();
	}

	void Ps2Gfx::Spotlight(const Spot &spot) {
		// The picture is its own texture: each pixel adds itself, multiplied by its
		// alpha and the light. No pixel is drawn twice, so all read the old picture.
		ReadFrame(DepthAlways, BlendAdd, PrimTriangleStrip);
		AddSpot(spot, false, 0);
		ReturnToFrame();
	}

	void Ps2Gfx::AddSpot(const Spot &spot, bool night, int firstLine) {
		constexpr int Segments = 32, Strips = NumSpotlightRings - 1;
		if (!HasRoom(64 + Strips * (Segments + 1) * 6 + Strips * 4))
			return;
		float sine[Segments + 1], cosine[Segments + 1];
		for (int i = 0; i <= Segments; i++) {
			const float angle = i % Segments * (6.2831853f / Segments);
			sine[i] = sinf(angle);
			cosine[i] = cosf(angle);
		}
		u32 rgb = RGBA(static_cast<u32>(spot.color.x * 128.f), static_cast<u32>(spot.color.y * 128.f),
		               static_cast<u32>(spot.color.z * 128.f), 0);
		if (night)
			rgb = LightAtNight(rgb) & 0xffffffU;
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
					const float px = spot.x + cosine[i] * ring.radius * spot.radiusX,
					            py = spot.y + sine[i] * ring.radius * spot.radiusY;
					const float bright = ring.brightness * spot.strength;
					const u32 alpha =
					  static_cast<u32>(std::min((night ? sqrtf(bright) : bright) * 128.f, 255.f));
					*cursor++ = FrameTexel(px, py, firstLine);
					*cursor++ = rgb | (alpha << 24) | (static_cast<u64>(FloatBits(1.f)) << 32);
					*cursor++ = At(px, py);
				}
		}
	}

	void Ps2Gfx::Darken(const BlockScene &scene, const Spot *spot, const SolidVertex *vertices,
	                    int count, const Solids &bright) {
		constexpr int StripWidth = 64;
		if (!HasRoom(4096 + bright.dotCount * 4))
			return;
		CloseDma();
		u64 *jump = cursor;
		cursor += 2;
		OpenDma();
		BlockScene plain = scene;
		plain.water = nullptr;
		plain.grass = nullptr;
		const void *const list = AddSolids(bright, &plain);
		std::swap(cursor, jump);
		Tag(DmaNext, 0, jump, VifNop, VifNop);
		cursor = jump;
		OpenDma();

		// The picture moves away, and what gets light comes back from there. In 720p, there is
		// only room for some lines at a time, because nobody needs the depth any more.
		const Buffer frame = GetFrame(drawBuffer);
		const bool whole = CanHideLight();
		constexpr int RoomForLines = 96;
		const int lines = whole ? frame.height : RoomForLines - 1;
		Buffer copy = frame;
		copy.page = spareBase / 32;
		if (!whole)
			copy.height = RoomForLines;
		const u64 screen = GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0);
		constexpr u64 NoAlpha = 0xff000000ULL << 32;
		for (int first = 0; first < frame.height; first += lines) {
			const int last = std::min(first + lines, frame.height);
			// a line more, in case an emulator looks a bit further down
			const int moved = std::min(first + copy.height, frame.height);
			const u64 move[][2] = {
			  {0, GS_TEXFLUSH},
			  {GS_SETREG_FRAME(copy.page, copy.stride, GS_PSM_CT32, 0), GS_FRAME_1},
			  {GS_SETREG_SCISSOR(0, copy.width - 1, 0, copy.height - 1), GS_SCISSOR_1},
			  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
			  {DepthAlways, GS_TEST_1},
			  {GS_SETREG_TEX0(frame.page * 32, frame.stride, GS_PSM_CT32, 10, 10, 1, 1, 0, 0, 0, 0, 0),
			   GS_TEX0_1},
			  {Nearest, GS_TEX1_1},
			  {Prim(PrimSprite, true, false, true), GS_PRIM},
			  {0x80808080U, GS_RGBAQ},
			};
			SetRegisters(move, sizeof(move) / sizeof(move[0]));
			*cursor++ = GifTag(frame.width / StripWidth, FormatRegisterList, 4);
			*cursor++ = RegUv | (RegXyz2 << 4) | (RegUv << 8) | (RegXyz2 << 12);
			for (int x = 0; x < frame.width; x += StripWidth)
				for (int end = 0; end < 2; end++) {
					const float px = static_cast<float>(x + end * StripWidth);
					*cursor++ = Texel(px, static_cast<float>(end ? moved : first));
					*cursor++ = Position(px + SameTexel, (end ? moved - first : 0) + SameTexel);
				}
			const u64 light[][2] = {
			  {0, GS_TEXFLUSH},
			  {screen, GS_FRAME_1},
			  {GS_SETREG_SCISSOR(0, frame.width - 1, first, last - 1), GS_SCISSOR_1},
			  {Prim(PrimSprite, false, false, false), GS_PRIM},
			  {0, GS_RGBAQ},
			  {At(0.f, 0.f), GS_XYZ2},
			  {At(ViewW + 1.f, ViewH + 1.f), GS_XYZ2},
			  {screen | NoAlpha, GS_FRAME_1},
			  {GS_SETREG_TEX0(copy.page * 32, copy.stride, GS_PSM_CT32, 10, 10, 1, 0, 0, 0, 0, 0, 0),
			   GS_TEX0_1},
			  {BlendAdd, GS_ALPHA_1},
			};
			SetRegisters(light, sizeof(light) / sizeof(light[0]));
			if (spot)
				AddSpot(*spot, true, first);

			const u64 lit[][2] = {
			  // without the alpha of the picture
			  {GS_SETREG_TEX0(copy.page * 32, copy.stride, GS_PSM_CT32, 10, 10, 0, 0, 0, 0, 0, 0, 0),
			   GS_TEX0_1},
			  {whole ? DepthNearer : DepthAlways, GS_TEST_1},
			  {Prim(PrimTriangle, true, true, false) | PrimGouraud, GS_PRIM},
			};
			SetRegisters(lit, sizeof(lit) / sizeof(lit[0]));
			u64 *const tag = cursor;
			cursor += 2;
			constexpr int MostVertices = 32766;
			const float top = first / scaleY, bottom = last / scaleY;
			int shown = 0;
			for (const SolidVertex *v = vertices, *end = vertices + count;
			     v < end && shown < MostVertices && HasRoom(1024); v += 3) {
				if (std::max(std::max(v[0].y, v[1].y), v[2].y) < top ||
				    std::min(std::min(v[0].y, v[1].y), v[2].y) > bottom)
					continue;
				for (int i = 0; i < 3; i++) {
					*cursor++ = FrameTexel(v[i].x, v[i].y, first);
					*cursor++ = LightAtNight(v[i].color) | (static_cast<u64>(FloatBits(1.f)) << 32);
					*cursor++ = At(v[i].x, v[i].y, static_cast<u32>(v[i].depth * ZMax));
				}
				shown += 3;
			}
			tag[0] = GifTag(shown, FormatRegisterList, 3);
			tag[1] = RegSt | (RegRgbaq << 4) | (RegXyz2 << 8);
			if (shown & 1)
				*cursor++ = 0; // whole quadwords only
		}

		// The highest bit of the alpha says where something is already, because DMA has some faces
		// twice.
		const u64 add[][2] = {
		  {screen, GS_FRAME_1},
		  {GS_SETREG_SCISSOR(0, frame.width - 1, 0, frame.height - 1), GS_SCISSOR_1},
		  {GS_SETREG_TEST(0, 0, 0, 0, 1, 0, 0, 0) | (whole ? DepthNearer : DepthAlways), GS_TEST_1},
		  {1, GS_FBA_1},
		};
		SetRegisters(add, sizeof(add) / sizeof(add[0]));
		CloseDma();
		Tag(DmaCall, 0, list, VifNop, VifNop);
		OpenDma();
		const u64 usual[][2] = {{0, GS_FBA_1}};
		SetRegisters(usual, 1);
		ReturnToFrame();
		state = State::Other;
	}

	void Ps2Gfx::Held(const Solids &solids) {
		if ((!solids.batchCount && !solids.vertexCount) || !HasRoom(4096))
			return;
		// the list comes first, and is used for each band
		CloseDma();
		u64 *jump = cursor;
		cursor += 2;
		OpenDma();
		const void *const list = AddSolids(solids, nullptr);
		std::swap(cursor, jump);
		Tag(DmaNext, 0, jump, VifNop, VifNop);
		cursor = jump;
		OpenDma();

		for (int y = 0; y < gs->Height; y += bandHeight) {
			StartBand(y);
			CloseDma();
			Tag(DmaCall, 0, list, VifNop, VifNop);
			OpenDma();
		}

		const u64 whole[][2] = {
		  {GS_SETREG_SCISSOR(0, gs->Width - 1, 0, gs->Height - 1), GS_SCISSOR_1},
		};
		SetRegisters(whole, 1);
		state = State::Other;
	}

	void Ps2Gfx::Outline(const Solids &solids) {
		if ((!solids.batchCount && !solids.vertexCount) || !HasRoom(4096))
			return;
		CloseDma();
		u64 *jump = cursor;
		cursor += 2;
		OpenDma();
		const void *const list = AddSolids(solids, nullptr);
		std::swap(cursor, jump);
		Tag(DmaNext, 0, jump, VifNop, VifNop);
		cursor = jump;
		OpenDma();

		// Nobody needs the alpha of the picture any more. Its highest bit says where the shape
		// is, and all around that, the same shape a little to each side makes the lines.
		const Buffer frame = GetFrame(drawBuffer);
		const u64 screen = GS_SETREG_FRAME(frame.page, frame.stride, GS_PSM_CT32, 0);
		constexpr u64 OnlyAlpha = 0x00ffffffULL << 32, NoAlpha = 0xff000000ULL << 32;
		const u64 setup[][2] = {
		  {screen | OnlyAlpha, GS_FRAME_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {DepthAlways, GS_TEST_1},
		  {Prim(PrimSprite, false, false, false), GS_PRIM},
		  {0, GS_RGBAQ},
		  {At(0.f, 0.f), GS_XYZ2},
		  {At(ViewW + 1.f, ViewH + 1.f), GS_XYZ2},
		  {Blend, GS_ALPHA_1},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
		for (int i = -1; i < NumOutlineSteps; i++) {
			if (i >= 0) {
				const int x = static_cast<int>(OutlineSteps[i][0] * 16.f),
				          y = static_cast<int>(OutlineSteps[i][1] * scaleY * 16.f);
				const u64 beside[][2] = {
				  {screen | NoAlpha, GS_FRAME_1},
				  // only where the bit is 0
				  {DepthAlways | GS_SETREG_TEST(0, 0, 0, 0, 1, 0, 0, 0), GS_TEST_1},
				  {GS_SETREG_XYOFFSET(2048 * 16 - x, 2048 * 16 - y), GS_XYOFFSET_1},
				};
				SetRegisters(beside, 3);
			}
			CloseDma();
			Tag(DmaCall, 0, list, VifNop, VifNop);
			OpenDma();
		}
		const u64 straight[][2] = {
		  {GS_SETREG_XYOFFSET(2048 * 16, 2048 * 16), GS_XYOFFSET_1}};
		SetRegisters(straight, 1);
		ReturnToFrame();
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
	                     u32 mix) {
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
		  {GS_SETREG_TEX0(from.page * 32, from.stride, GS_PSM_CT32, 10, 10, 1, 1, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {GS_SETREG_CLAMP(2, 2, 0, from.width - 1, 0, from.height - 1), GS_CLAMP_1},
		  {Bilinear, GS_TEX1_1},
		  {GS_SETREG_ALPHA(0, 1, 2, 1, mix), GS_ALPHA_1},
		  {Prim(PrimSprite, true, mix < 0x80, true), GS_PRIM},
		  {0x80808080U, GS_RGBAQ},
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
		// Everything with depth has been drawn by now, so there is room.
		// As in GLBloomFilter: halve the picture a few times, then put the small ones
		// on top of the larger ones again, which gives a wide and smooth blur.
		constexpr int Levels = 4;
		const u32 page = spareBase / 32;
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

	void Ps2Gfx::Minimap(const uint16_t *pixels, bool changed, float left, float top, float size,
	                     float x, float y) {
		constexpr int quadwords = MinimapSize * MinimapSize / 8;
		if (!HasRoom(128))
			return;
		if (changed)
			UploadImage(pixels, minimapBase, MinimapSize / 64, GS_PSM_CT16, MinimapSize,
			            MinimapSize, quadwords, false);
		constexpr float Whole = MinimapSize;
		const float u = left - floorf(left / Whole) * Whole, v = top - floorf(top / Whole) * Whole;
		const u64 setup[][2] = {
		  {DepthAlways, GS_TEST_1},
		  {GS_SETREG_ZBUF(depthPage, GS_PSMZ_16S & 15, 1), GS_ZBUF_1},
		  {GS_SETREG_TEX0(minimapBase, MinimapSize / 64, GS_PSM_CT16, 7, 7, 0, 1, 0, 0, 0, 0, 0),
		   GS_TEX0_1},
		  {GS_SETREG_CLAMP(0, 0, 0, 0, 0, 0), GS_CLAMP_1}, // repeat it
		  {scaleY == 1.f && squeeze == 1.f && size == Whole ? Nearest : Bilinear, GS_TEX1_1},
		  {Prim(PrimSprite, true, false, true), GS_PRIM},
		  {0x80808080U, GS_RGBAQ},
		  {Texel(u, v), GS_UV},
		  {At(Squeezed(x), y), GS_XYZ2},
		  {Texel(u + size, v + size), GS_UV},
		  {At(Squeezed(x + MinimapSize), y + MinimapSize), GS_XYZ2},
		  {GS_SETREG_CLAMP(1, 1, 0, 0, 0, 0), GS_CLAMP_1},
		};
		SetRegisters(setup, sizeof(setup) / sizeof(setup[0]));
		state = State::Other;
	}
} // namespace ps2
