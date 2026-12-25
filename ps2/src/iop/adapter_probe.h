// OpenSpades PS2 port. GPL-3.0-or-later, see ../../../LICENSE.
#pragma once

/** What to ask for, as the first letter of the module's argument. */
#define PROBE_REVISION '0' /* 0x3x or 0x2x on every console, 0 if nobody answers */
#define PROBE_SLOT '1'     /* bit 0 is set if nothing is in the expansion bay */
#define PROBE_POWER '2'    /* bits 0 and 2 are set while the adapter is on */
#define PROBE_CHIP '3'
#define PROBE_PARTS '4' /* bit 0 is the network, bit 1 the hard disk */
#define PROBE_DRIVER '5'

/** The answer to anything else. */
#define PROBE_NONSENSE 0xffff

/** A module's answer: the lowest bits tell the system not to keep it. */
#define PROBE_ANSWER(value) (((value) & 0xffff) << 2 | 1)
#define PROBE_VALUE(answer) ((answer) >> 2 & 0xffff)
