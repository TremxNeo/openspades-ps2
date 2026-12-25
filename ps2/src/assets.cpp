// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "assets.h"

#include <cstring>

#include <Core/Exception.h>

namespace ps2 {
	namespace {
		uint32_t ReadWord(const unsigned char *p) {
			uint32_t v;
			std::memcpy(&v, p, sizeof(v));
			return v;
		}
		constexpr uint32_t NumBlobs = 2 + static_cast<uint32_t>(ModelId::Count) +
		                              2 * static_cast<uint32_t>(SoundId::Count);
	} // namespace

	Assets::Assets(const unsigned char *pack, std::size_t size) : pack(pack) {
		if (size < 8 || std::memcmp(pack, "OSP2", 4) != 0 || ReadWord(pack + 4) != NumBlobs)
			SPRaise("The asset pack does not match this build");
	}

	Assets::Blob Assets::Get(int index) const {
		const unsigned char *entry = pack + 8 + index * 8;
		return {pack + ReadWord(entry), ReadWord(entry + 4)};
	}
} // namespace ps2
