// OpenSpades PS2 port. GPL-3.0-or-later, see ../../../../LICENSE.
//
// What the game and `echo.c` have to agree on.
#pragma once

/** The number that the module answers to. */
#define ECHO_RPC 0x4f534543

/** How many sizes of rooms there are. Each is half as large again as the one before. */
#define ECHO_SIZES 7
/**
 * What the smallest to the largest room are of a hall that a sound stays in for 2 seconds, in
 * 64ths. That is how long the desktop version lets it stay if the walls are 15 blocks away.
 */
#define ECHO_SCALES { 11, 16, 24, 36, 54, 81, 122 }
#define ECHO_FULL_SCALE 64
#define ECHO_FULL_BLOCKS 15

/** The end of the sound memory is needed for the echo of the largest room. */
#define ECHO_MEMORY (88 * 1024)

/** The first voices have an echo, the rest do not. */
#define ECHO_VOICES 20

typedef struct {
	unsigned int size;
	/** Of the sound, 0x7fff is all of it. */
	unsigned int amount;
	unsigned int unused[2];
} EchoRequest;
