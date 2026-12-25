// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>

namespace ps2 {
	/**
	 * Reads a small file from the memory card in `port` (0 or 1). `path` starts at the
	 * root of the card, without a slash. Returns its size, or -1.
	 */
	int ReadCardFile(int port, const char *path, void *out, std::size_t capacity);
	/** Writes a file into `folder`, which it makes if there is none. */
	bool WriteCardFile(int port, const char *folder, const char *name, const void *data,
	                   std::size_t size);
} // namespace ps2
