// OpenSpades PS2 port. GPL-3.0-or-later, see ../../../../LICENSE.
//
// Runs on the I/O processor, next to `audsrv`, which plays the sounds but knows nothing of
// the echo that the sound chip can make: every sound goes round in a part of the sound
// memory, as between two pairs of walls, and gets weaker each time. The lengths of those
// ways are what makes a room large or small.
#include <irx.h>
#include <libsd.h>
#include <loadcore.h>
#include <sifcmd.h>
#include <thbase.h>
#include <types.h>

#include "echo.h"

IRX_ID("echo", 1, 0);

/** `audsrv` plays everything on the second half of the chip. */
#define CORE 1
#define REG(offset) (*(volatile u16 *)(0xbf900000 + (offset)))
/** Where the work area begins. */
#define START_HIGH REG(0x2e0 + CORE * 0x400)
#define START_LOW REG(0x2e2 + CORE * 0x400)
/** 22 places in the work area, two registers each. */
#define PLACE_HIGH(i) REG(0x2e4 + CORE * 0x400 + (i) * 4)
#define PLACE_LOW(i) REG(0x2e6 + CORE * 0x400 + (i) * 4)
/** 10 factors. */
#define FACTOR(i) REG(0x774 + CORE * 0x28 + (i) * 2)

#define MEMORY_END 0x200000

/** The hall of the sound chip's first library, in 8 bytes: 4 values, or 1/6 ms. */
static const u16 places[22] = {
  0x1a5, 0x139,                   // back from the last two, which make it less regular
  0x15ba, 0x11bb,                 // where the sound comes in, left and right
  0x14c2, 0x10bd, 0x11bc, 0x0dc1, // what is heard of it
  0x11c0, 0x0dc3,                 // where it has reached the other wall
  0x0dc0, 0x09c1,                 // the same for those that change sides
  0x0bc4, 0x07c1, 0x0a00, 0x06cd, //
  0x09c2, 0x05c1,                 //
  0x05c0, 0x041a, 0x0274, 0x013a, // the last two
};
#define HALL_SIZE 0x15bc
static const u16 factors[10] = {
  0x6000,                         // walls swallow high sounds first
  0x5000, 0x4c00, 0xb800, 0xbc00, // what is heard
  0xc000,                         // half of it comes back from a wall
  0x6000, 0x5c00,                 // the last two
  0x8000, 0x8000,                 // all of the sound goes in
};

static u8 nothing[2048] __attribute__((aligned(16)));
static EchoRequest request __attribute__((aligned(16)));
static unsigned int size = ECHO_SIZES, amount;

static void SetAmount(unsigned int value) {
	amount = value;
	sceSdSetParam(CORE | SD_PARAM_EVOLL, value);
	sceSdSetParam(CORE | SD_PARAM_EVOLR, value);
}

/** A jump in how loud it is would be heard. */
static void Fade(unsigned int to) {
	enum { Steps = 16 };
	const int from = amount, change = (int)to - from;
	int i;
	if (change == 0)
		return;
	for (i = 1; i <= Steps; i++) {
		SetAmount(from + change * i / Steps);
		DelayThread(4000);
	}
}

static void SetSize(unsigned int newSize) {
	static const u8 scales[ECHO_SIZES] = ECHO_SCALES;
	const u32 scale = scales[newSize];
	const u32 start = (MEMORY_END - HALL_SIZE * 8 * scale / ECHO_FULL_SCALE) & ~127;
	u32 at;
	int i;

	sceSdSetCoreAttr(CORE | SD_CORE_EFFECT_ENABLE, 0);
	for (i = 0; i < 22; i++) {
		// the chip wants to know which value it is
		const u32 place = places[i] * scale / ECHO_FULL_SCALE * 4;
		PLACE_HIGH(i) = place >> 16;
		PLACE_LOW(i) = place;
	}
	for (i = 0; i < 10; i++)
		FACTOR(i) = factors[i];
	START_HIGH = start >> 17;
	START_LOW = start >> 1;
	// what the last room has left there would be heard
	for (at = start; at < MEMORY_END; at += sizeof(nothing)) {
		const u32 left = MEMORY_END - at;
		sceSdVoiceTrans(0, SD_TRANS_WRITE | SD_TRANS_MODE_DMA, nothing, (u32 *)at,
		                left < sizeof(nothing) ? left : sizeof(nothing));
		sceSdVoiceTransStatus(0, 1);
	}
	sceSdSetCoreAttr(CORE | SD_CORE_EFFECT_ENABLE, 1);
	size = newSize;
}

static void *Handle(int function, void *data, int length) {
	const EchoRequest *wanted = data;
	(void)function;
	(void)length;
	if (wanted->size < ECHO_SIZES && wanted->amount <= 0x7fff) {
		if (wanted->size != size) {
			Fade(0);
			SetSize(wanted->size);
		}
		Fade(wanted->amount);
	}
	return data;
}

static void Run(void *unused) {
	static SifRpcDataQueue_t queue;
	static SifRpcServerData_t server;
	(void)unused;
	sceSdSetSwitch(CORE | SD_SWITCH_VMIXEL, (1 << ECHO_VOICES) - 1);
	sceSdSetSwitch(CORE | SD_SWITCH_VMIXER, (1 << ECHO_VOICES) - 1);
	SetAmount(0);
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&queue, GetThreadId());
	sceSifRegisterRpc(&server, ECHO_RPC, Handle, &request, 0, 0, &queue);
	sceSifRpcLoop(&queue);
}

int _start(int argc, char **argv) {
	iop_thread_t thread;
	int id;
	(void)argc;
	(void)argv;
	thread.attr = TH_C;
	thread.option = 0;
	thread.thread = Run;
	thread.stacksize = 0x800;
	// everything else there is more urgent
	thread.priority = 0x50;
	id = CreateThread(&thread);
	if (id <= 0 || StartThread(id, 0) < 0)
		return MODULE_NO_RESIDENT_END;
	return MODULE_RESIDENT_END;
}
