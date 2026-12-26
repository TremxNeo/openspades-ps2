// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>
#include <cstdlib>

#include <Core/Math.h>

namespace ps2 {
	/**
	 * How strong the light on a face is compared to open ground in the sun, for
	 * each colour. After `Shadow/Common.fs` and `Shadow/MapRadiosity.fs`: the sun
	 * stands in the direction (0, -1, -1), and everything gets some light from the
	 * sky, which has the colour of the fog.
	 */
	class Lighting {
	public:
		explicit Lighting(spades::IntVector3 fogColor);

		/** `sun` and `sky` are 0 to 1. */
		spades::Vector3 Get(float sun, float sky) const;

		// as in GLMapChunk::EmitVertex
		static constexpr float SunOnTop = 220.f / 255.f, SunOnSide = 1.f;
		// as in Radiosity_Map
		static constexpr float SkyOnTop = 1.f, SkyOnSide = 0.8f, SkyOnCeiling = 0.6f;

	private:
		spades::Vector3 ambient, open;
	};

	/** What light and distance do to the colours of the map. */
	struct Atmosphere {
		enum Level {
			Top,        ///< the top of a column, whose colour already has its light in it
			ShadedTop,  ///< the same, for one without sun
			SunnySide,  ///< the side that faces the sun
			Side,       ///< a side without sun
			Foot,       ///< the same, close to the ground
			ShadedSide, ///< the side of a top that already is in the shadow
			Ceiling,
			NumLevels
		};
		/** Steps from the eye to where the fog hides everything, and how far tables go. */
		enum { Steps = 128, TableSize = 160 };

		/** What to follow the desktop version in. */
		struct Style {
			bool sunlight = true, fog = true, water = true;
			/**
			 * No light but that of lamps and flashes. All colours are those with full light on
			 * them, and `Gfx::Darken` does the rest.
			 */
			bool night = false;
			/** How many blocks one's flashlight reaches. */
			uint8_t lightReach = 60;
			bool operator==(const Style &s) const {
				return sunlight == s.sunlight && fog == s.fog && water == s.water &&
				       night == s.night && lightReach == s.lightReach;
			}
		};

		/** How much is left of a colour at some distance; the rest is the fog's colour. */
		struct Seen {
			float r, g, b;
			/** The same for the light of the flashlight. */
			float glow;
		};

		spades::IntVector3 fogColor;
		/** Until `Set`, the fog hides everything. */
		float stepsPerBlock = 0.f;
		Seen sides[TableSize] __attribute__((aligned(16))) = {};
		/** Flat ground only gets the flashlight at a slant. */
		Seen ground[TableSize] __attribute__((aligned(16)));
		/**
		 * Water reflects more of the sky the flatter you look at it. Waves tilt it,
		 * which has the same effect as moving it closer or farther.
		 */
		Seen water[TableSize] __attribute__((aligned(16)));

		void Set(Style style, spades::IntVector3 fogColor, float fogDistance);
		/** `height` is how far the eye is above the water. */
		void SetWater(Style style, float fogDistance, float height);
		bool HasWaves() const { return waterStyle.water; }
		bool IsNight() const { return night; }
		/** What the fog leaves of light at some distance. At night, the colour is without it. */
		float GetSeenLight(float t) const { return night ? 1.f : GetFog(t).g; }

		/**
		 * The colour of a face in some light, up close. The alpha is how much brighter
		 * the flashlight makes it (0x80 is twice as bright), for `Gfx::Spotlight`.
		 */
		uint32_t Light(uint32_t color, Level level) const {
			const uint16_t(&l)[4] = light.part[level];
			auto part = [](uint32_t v, uint32_t f) {
				v = v * f >> 8;
				return v < 255U ? v : 255U;
			};
			return part(color & 0xffU, l[0]) | (part((color >> 8) & 0xffU, l[1]) << 8) |
			       (part((color >> 16) & 0xffU, l[2]) << 16) | (static_cast<uint32_t>(l[3]) << 24);
		}
		/** What fog does to things that are not part of the map. Any distance will do. */
		const Seen &GetFog(float t) const { return sides[Step(t)]; }
		/** All of them, for `Steps` steps and more. */
		const Seen *GetFogTable() const { return sides; }
		float GetStepsPerBlock() const { return stepsPerBlock; }
		/** Mixes in the fog. Any distance will do. */
		uint32_t Fog(uint32_t color, float t) const { return Apply(color, sides, t) | (color & 0xff000000U); }
		/** The same as VU1 does for a face of the map. */
		uint32_t Fog(uint32_t color, const Seen *table, float t, int wave = 0) const {
			const Seen &seen = table[Step(t) + wave];
			return Apply(color, table, t, wave) |
			       (static_cast<uint32_t>((color >> 24) * seen.glow) << 24);
		}

		/** The light of each level, and the flashlight's: 256 is 1. */
		struct Lights {
			uint16_t part[NumLevels][4];

			/** Whether anyone would see the difference. */
			bool IsLike(const Lights &other) const {
				for (int i = 0; i < NumLevels; i++)
					for (int j = 0; j < 4; j++)
						if (std::abs(part[i][j] - other.part[i][j]) > 5)
							return false;
				return true;
			}
		};
		const Lights &GetLights() const { return light; }

	private:
		Lights light;
		bool night = false;
		/** What `water` is for. */
		Style waterStyle;
		float waterDistance = 0.f, waterHeight = 0.f;

		int Step(float t) const {
			const float step = t * stepsPerBlock;
			return step < Steps ? static_cast<int>(step) : +Steps;
		}
		uint32_t Apply(uint32_t color, const Seen *table, float t, int wave = 0) const {
			const Seen &seen = table[Step(t) + wave];
			auto part = [](uint32_t v, int fog, float s) {
				return static_cast<uint32_t>(fog + (static_cast<int>(v & 0xffU) - fog) * s);
			};
			return part(color, fogColor.x, seen.r) | (part(color >> 8, fogColor.y, seen.g) << 8) |
			       (part(color >> 16, fogColor.z, seen.b) << 16);
		}
	};
} // namespace ps2
