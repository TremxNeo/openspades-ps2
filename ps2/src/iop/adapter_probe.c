// OpenSpades PS2 port. GPL-3.0-or-later, see ../../../LICENSE.
//
// Runs on the console's second processor, the only one that can see the registers of
// the expansion bay. The driver of the network adapter only says yes or no. This tells
// what is there: it reads one value, answers with it and does not stay in memory.
#include <dev9regs.h>
#include <irx.h>
#include <loadcore.h>
#include <speedregs.h>
#include <types.h>

#include "adapter_probe.h"

IRX_ID("adapter_probe", 1, 0);

/** Whether some module offers the functions of ps2dev9 already. */
static int IsDriverThere(void) {
	static const char name[8] = "dev9";
	const lc_internals_t *const all = GetLoadcoreInternalData();
	const iop_library_t *library = all ? all->let_next : 0;
	for (; library; library = library->prev) {
		int i = 0;
		while (i < 8 && library->name[i] == name[i])
			i++;
		if (i == 8)
			return 1;
	}
	return 0;
}

int _start(int argc, char **argv) {
	USE_DEV9_REGS;
	USE_SPD_REGS;
	int value = PROBE_NONSENSE;
	switch (argc > 1 ? argv[1][0] : 0) {
		case PROBE_REVISION: value = DEV9_REG(DEV9_R_REV); break;
		case PROBE_SLOT: value = DEV9_REG(DEV9_R_1462); break;
		case PROBE_POWER: value = DEV9_REG(DEV9_R_POWER); break;
		// these two only while it has power, or the processor may stop here
		case PROBE_CHIP: value = SPD_REG16(SPD_R_REV_1); break;
		case PROBE_PARTS: value = SPD_REG16(SPD_R_REV_3); break;
		case PROBE_DRIVER: value = IsDriverThere(); break;
	}
	return PROBE_ANSWER(value);
}
