// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "atmosphere.h"

#include <algorithm>
#include <cmath>

using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;

namespace ps2 {
	namespace {
		/** Light that the ground throws back; the desktop version calculates it. */
		constexpr float Bounce = 0.08f;
		constexpr float Sun = 0.6f;

		inline float Clamp(float v) { return std::max(0.f, std::min(v, 1.f)); }

		/** How much of a colour the fog hides. */
		Vector3 FogDensity(float distance, bool curved) {
			distance = Clamp(distance);
			if (!curved)
				return MakeVector3(distance, distance, distance);
			// as in Fog.vs: blue first, red last
			const float red = distance * distance;
			const float blue = 1.f - (1.f - red) * (1.f - red);
			// That is for squared colours. This comes close for the usual ones.
			auto shown = [](float v) { return v * (1.35f - 0.35f * v); };
			return MakeVector3(shown(red), shown(red + (blue - red) * 0.3f), shown(blue));
		}

		Tone MakeTone(Vector3 keep, IntVector3 fog, Vector3 hidden) {
			const auto part = [](float v) { return static_cast<int>(v * 256.f); };
			const auto rest = [](int color, float v) {
				return static_cast<uint32_t>(std::min(color * v, 255.f));
			};
			Tone tone;
			// not quite 1, so that the sum cannot be more than 255
			tone.r = static_cast<uint16_t>(std::min(part(keep.x), 256 - part(hidden.x)));
			tone.g = static_cast<uint16_t>(std::min(part(keep.y), 256 - part(hidden.y)));
			tone.b = static_cast<uint16_t>(std::min(part(keep.z), 256 - part(hidden.z)));
			tone.unused = 0;
			tone.add = 0x80000000U | rest(fog.x, hidden.x) | (rest(fog.y, hidden.y) << 8) |
			           (rest(fog.z, hidden.z) << 16);
			return tone;
		}
	} // namespace

	Lighting::Lighting(IntVector3 fogColor) {
		// as in GLShadowShader
		auto squared = [](int v) { return v * v / (255.f * 255.f); };
		ambient = MakeVector3(squared(fogColor.x), squared(fogColor.y), squared(fogColor.z)) * .5f;
		const float luminance = (ambient.x + ambient.y + ambient.z) / 3.f;
		if (luminance < 0.35f)
			ambient += (ambient + 0.003f) / (luminance + 0.003f) * (0.35f - luminance);
		ambient += MakeVector3(Bounce, Bounce, Bounce);
		open = ambient * SkyOnTop + Sun * SunOnTop;
	}

	Vector3 Lighting::Get(float sun, float sky) const {
		const Vector3 light = ambient * sky + Sun * sun;
		return MakeVector3(sqrtf(light.x / open.x), sqrtf(light.y / open.y),
		                   sqrtf(light.z / open.z));
	}

	void Atmosphere::Set(Style style, IntVector3 fogColor, float fogDistance) {
		stepsPerBlock = Steps / fogDistance;

		const Lighting lighting(fogColor);
		Vector3 light[NumLevels];
		if (style.sunlight) {
			light[Top] = MakeVector3(1.f, 1.f, 1.f);
			// a little less than in the desktop version, or edges would disappear
			light[SunnySide] = lighting.Get(Lighting::SunOnSide, Lighting::SkyOnSide) * 0.93f;
			light[Side] = lighting.Get(0.f, Lighting::SkyOnSide);
			light[Foot] = lighting.Get(0.f, Lighting::SkyOnSide * 0.7f);
			const float shaded = sqrtf(Lighting::SkyOnSide / Lighting::SkyOnTop);
			light[ShadedSide] = MakeVector3(shaded, shaded, shaded);
			light[Ceiling] = lighting.Get(0.f, Lighting::SkyOnCeiling);
		} else {
			// as in SWMapRenderer
			const float plain[NumLevels] = {1.f, 1.f, 0.75f, 0.75f, 0.75f, 0.5f};
			for (int i = 0; i < NumLevels; i++)
				light[i] = MakeVector3(plain[i], plain[i], plain[i]);
		}
		for (int step = 0; step < Steps + Extra; step++) {
			const Vector3 hidden = FogDensity((step + 0.5f) / Steps, style.fog);
			const Vector3 seen = MakeVector3(1.f, 1.f, 1.f) - hidden;
			for (int i = 0; i < NumLevels; i++)
				tones[i][step] =
				  MakeTone(MakeVector3(seen.x * light[i].x, seen.y * light[i].y, seen.z * light[i].z),
				           fogColor, hidden);
		}
	}

	void Atmosphere::SetWater(Style style, IntVector3 fogColor, float fogDistance, float height) {
		height = std::max(height, 0.5f);
		for (int step = 0; step < Steps + WaveExtra; step++) {
			const float t = (step + 0.5f) / Steps;
			Vector3 seen = MakeVector3(1.f, 1.f, 1.f) - FogDensity(t, style.fog);
			if (style.water) {
				// Schlick's approximation of how much still water reflects
				const float distance = t * fogDistance;
				const float slant =
				  1.f - height / sqrtf(height * height + distance * distance);
				const float squared = slant * slant;
				seen *= 1.f - (0.02f + 0.98f * squared * squared * slant) * 0.9f;
			}
			water[step] = MakeTone(seen, fogColor, MakeVector3(1.f, 1.f, 1.f) - seen);
		}
	}
} // namespace ps2
