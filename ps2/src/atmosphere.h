// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstdint>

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

	/**
	 * What distance and light do to a colour: `color * (r, g, b) / 256 + add`. The
	 * alpha becomes how much brighter the flashlight makes it (0x80 is twice as
	 * bright), for `Gfx::Spotlight`.
	 */
	struct Tone {
		uint16_t r, g, b, unused;
		uint32_t add;

		inline uint32_t Apply(uint32_t color) const {
			return ((((color & 0xffU) * r) >> 8) | (((color >> 8) & 0xffU) * g & 0xff00U) |
			        ((((color >> 16) & 0xffU) * b & 0xff00U) << 8)) +
			       add;
		}
	};

	/** Tables of `Tone`s by distance, for each kind of face. */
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
		/** Steps from the eye to where the fog hides everything. */
		enum { Steps = 128, Extra = 4, WaveExtra = 32 };

		/** What to follow the desktop version in. */
		struct Style {
			bool sunlight = true, fog = true, water = true;
			bool operator==(const Style &s) const {
				return sunlight == s.sunlight && fog == s.fog && water == s.water;
			}
		};

		float stepsPerBlock;
		Tone tones[NumLevels][Steps + Extra];
		/**
		 * Water reflects more of the sky the flatter you look at it. Waves tilt it,
		 * which has the same effect as moving it closer or farther.
		 */
		Tone water[Steps + WaveExtra];

		void Set(Style style, spades::IntVector3 fogColor, float fogDistance);
		/** `height` is how far the eye is above the water. */
		void SetWater(Style style, spades::IntVector3 fogColor, float fogDistance, float height);

		/** `t` is the horizontal distance, at most the fog distance and a block. */
		inline uint32_t Shade(uint32_t color, int level, float t) const {
			return tones[level][static_cast<int>(t * stepsPerBlock)].Apply(color);
		}
		inline uint32_t ShadeWater(uint32_t color, float t, int wave) const {
			return water[static_cast<int>(t * stepsPerBlock) + wave].Apply(color);
		}
		/** For things that are not part of the map. Any distance will do. */
		uint32_t Fog(uint32_t color, float t) const {
			const int step = static_cast<int>(t * stepsPerBlock);
			return (tones[Top][step < Steps ? step : Steps].Apply(color) & 0xffffffU) |
			       (color & 0xff000000U);
		}
	};
} // namespace ps2
