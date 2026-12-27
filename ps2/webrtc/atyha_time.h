/* Atyha's messages carry the time, and a relay takes none from another day. */
#pragma once
#include <time.h>
#include "system.h"
#define time(out) ((time_t)webrtc_time(NULL))
