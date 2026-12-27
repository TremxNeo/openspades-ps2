// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "system.h"

#include <ctime>

#include <mbedtls/platform_time.h>
#include <mbedtls/platform_util.h>

mbedtls_ms_time_t mbedtls_ms_time() { return static_cast<mbedtls_ms_time_t>(webrtc_now()); }

// newlib's `gmtime_r` takes its own `time_t`, and Mbed TLS only wants the date
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *time, struct tm *out) {
	long long days = *time / 86400, rest = *time % 86400;
	*out = {};
	out->tm_hour = static_cast<int>(rest / 3600);
	out->tm_min = static_cast<int>(rest / 60 % 60);
	out->tm_sec = static_cast<int>(rest % 60);
	// years that begin in March have the leap day at their end
	days += 719468;
	const long long era = days / 146097;
	const int day = static_cast<int>(days % 146097);
	const int year = (day - day / 1460 + day / 36524 - day / 146096) / 365;
	const int ofYear = day - (365 * year + year / 4 - year / 100);
	const int month = (5 * ofYear + 2) / 153;
	out->tm_mday = ofYear - (153 * month + 2) / 5 + 1;
	out->tm_mon = month < 10 ? month + 2 : month - 10;
	out->tm_year = static_cast<int>(year + era * 400 + (month >= 10)) - 1900;
	return out;
}
