// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

/*
 * The console's CPU can use VU0 like a part of itself, for four numbers at a time. Only the main
 * thread may do that: the system would not keep the registers for two of them. The compiler
 * never touches these registers, and nothing expects them to stay as they are during a call.
 *
 * Everything that VU0 does is also there in C++, for the checks on a PC.
 */
#if defined(_EE) && !defined(PS2_WITHOUT_VU0)
#define PS2_VU0 1
#else
#define PS2_VU0 0
#endif
