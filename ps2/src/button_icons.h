// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

/*
 * Pictures of the controller's buttons, as letters for texts: `ICON_CROSS " go on"`. They are
 * in the part of Unicode that is left to everybody, and ui.cpp draws them. translations.txt
 * has them as [CROSS]. tools/button_icons.py makes the pictures and reads this list.
 */
#define ICON_CROSS "\uE000"
#define ICON_CIRCLE "\uE001"
#define ICON_SQUARE "\uE002"
#define ICON_TRIANGLE "\uE003"
#define ICON_L1 "\uE004"
#define ICON_R1 "\uE005"
#define ICON_L2 "\uE006"
#define ICON_R2 "\uE007"
/** The sticks when they are pressed, and when they are moved. */
#define ICON_L3 "\uE008"
#define ICON_R3 "\uE009"
#define ICON_LSTICK "\uE00A"
#define ICON_RSTICK "\uE00B"
#define ICON_SELECT "\uE00C"
#define ICON_START "\uE00D"
/** The d-pad: all of it, or some of its directions. */
#define ICON_DPAD "\uE00E"
#define ICON_DPAD_UP "\uE00F"
#define ICON_DPAD_DOWN "\uE010"
#define ICON_DPAD_LEFT "\uE011"
#define ICON_DPAD_RIGHT "\uE012"
#define ICON_DPAD_LEFT_RIGHT "\uE013"
#define ICON_DPAD_UP_DOWN "\uE014"
