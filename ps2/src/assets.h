// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The packed models, sounds and pictures. `tools/make_assets.py` makes the pack
// and the generated header.
#pragma once

#include <cstddef>
#include <cstdint>

#include <assets_gen.h>

namespace ps2 {
	class Assets {
	public:
		struct Blob {
			const unsigned char *data;
			std::size_t size;
		};

		/** `pack` must stay valid, and be 16-byte aligned on the PS2. */
		Assets(const unsigned char *pack, std::size_t size);

		/** 8-bit indices, `SheetSize` squared, then 256 colours in GS order. */
		Blob GetSheet() const { return Get(0); }
		/** `Gfx/Title/LogoSmall.png`, 256 by 64 pixels in GS order. */
		Blob GetLogo() const { return Get(1); }
		Blob GetModel(ModelId id) const { return Get(2 + static_cast<int>(id)); }
		Blob GetSound(SoundId id) const {
			return Get(2 + static_cast<int>(ModelId::Count) + static_cast<int>(id));
		}
		/** How it sounds from behind a wall. Empty if that cannot happen. */
		Blob GetDullSound(SoundId id) const {
			return Get(2 + static_cast<int>(ModelId::Count) + static_cast<int>(SoundId::Count) +
			           static_cast<int>(id));
		}

	private:
		const unsigned char *pack;

		Blob Get(int index) const;
	};
} // namespace ps2
