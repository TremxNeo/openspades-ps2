// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The toolchain has no libatomic. Only one thread runs OpenSpades' code, so nothing can
// come between these steps.

extern "C" {
unsigned int __atomic_fetch_add_4(volatile void *p, unsigned int v, int) {
	volatile unsigned int *const q = static_cast<volatile unsigned int *>(p);
	const unsigned int old = *q;
	*q = old + v;
	return old;
}
unsigned int __atomic_fetch_sub_4(volatile void *p, unsigned int v, int) {
	volatile unsigned int *const q = static_cast<volatile unsigned int *>(p);
	const unsigned int old = *q;
	*q = old - v;
	return old;
}
unsigned int __atomic_exchange_4(volatile void *p, unsigned int v, int) {
	volatile unsigned int *const q = static_cast<volatile unsigned int *>(p);
	const unsigned int old = *q;
	*q = v;
	return old;
}
}
