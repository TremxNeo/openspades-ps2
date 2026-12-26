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

		/**
		 * How much the flashlight shows at a distance, straight ahead of it, as in
		 * ClientPlayer::AddToSceneFirstPersonView.
		 */
		float Flashlight(float distance, int reach) {
			const float v = Clamp(1.f - distance / std::max(reach, 1));
			return v * v;
		}
		/**
		 * The same if there is no other light. The colours of the game are close to the square
		 * root of the light. Adding it to the sun's makes little of that, but alone it counts.
		 */
		float FlashlightAtNight(float distance, int reach) {
			return Clamp(1.f - distance / std::max(reach, 1));
		}
		/** `Gfx::Shine` takes what has no glow at all for the sky. */
		constexpr float LeastGlow = 0.02f;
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

	void Atmosphere::Set(Style style, IntVector3 color, float fogDistance) {
		fogColor = color;
		stepsPerBlock = Steps / fogDistance;

		night = style.night;

		const Lighting lighting(fogColor);
		Vector3 lights[NumLevels];
		if (style.night) {
			// One could not see any edges if all sides were the same.
			const float plain[NumLevels] = {1.f, 1.f, .92f, .8f, .7f, .8f, .75f};
			for (int i = 0; i < NumLevels; i++)
				lights[i] = MakeVector3(plain[i], plain[i], plain[i]);
		} else if (style.sunlight) {
			lights[Top] = lights[ShadedTop] = MakeVector3(1.f, 1.f, 1.f);
			// a little less than in the desktop version, or edges would disappear
			lights[SunnySide] = lighting.Get(Lighting::SunOnSide, Lighting::SkyOnSide) * 0.93f;
			lights[Side] = lighting.Get(0.f, Lighting::SkyOnSide);
			lights[Foot] = lighting.Get(0.f, Lighting::SkyOnSide * 0.7f);
			const float shaded = sqrtf(Lighting::SkyOnSide / Lighting::SkyOnTop);
			lights[ShadedSide] = MakeVector3(shaded, shaded, shaded);
			lights[Ceiling] = lighting.Get(0.f, Lighting::SkyOnCeiling);
		} else {
			// as in SWMapRenderer
			const float plain[NumLevels] = {1.f, 1.f, 1.f, 0.75f, 0.75f, 0.75f, 0.5f};
			for (int i = 0; i < NumLevels; i++)
				lights[i] = MakeVector3(plain[i], plain[i], plain[i]);
		}
		// The flashlight makes less of a difference where the sun shines.
		const float shown[NumLevels] = {0.7f, 1.5f, 0.6f, 1.3f, 1.5f, 1.3f, 0.6f};
		for (int i = 0; i < NumLevels; i++) {
			const float parts[4] = {lights[i].x * 256.f, lights[i].y * 256.f, lights[i].z * 256.f,
			                        style.night ? 128.f : shown[i] * 128.f};
			for (int j = 0; j < 4; j++)
				light.part[i][j] = static_cast<uint16_t>(parts[j] + 0.5f);
		}

		for (int step = 0; step < TableSize; step++) {
			const float distance = (step + 0.5f) / stepsPerBlock;
			const float slant = 4.f / sqrtf(16.f + distance * distance);
			const Vector3 seen =
			  MakeVector3(1.f, 1.f, 1.f) - FogDensity((step + 0.5f) / Steps, style.fog);
			if (night) {
				const float glow = FlashlightAtNight(distance, style.lightReach);
				sides[step] = {seen.x, seen.y, seen.z, glow};
				ground[step] = {seen.x, seen.y, seen.z, glow * sqrtf(slant)};
				continue;
			}
			const float glow = Flashlight(distance, style.lightReach) * seen.y;
			sides[step] = {seen.x, seen.y, seen.z, std::max(glow, LeastGlow)};
			ground[step] = {seen.x, seen.y, seen.z, std::max(glow * slant, LeastGlow)};
		}
	}

	void Atmosphere::SetWater(Style style, float fogDistance, float height) {
		height = std::max(height, 0.5f);
		// nobody can see less than that
		if (style == waterStyle && fogDistance == waterDistance &&
		    fabsf(height - waterHeight) < waterHeight * 0.02f)
			return;
		waterStyle = style;
		waterDistance = fogDistance;
		waterHeight = height;
		for (int step = 0; step < TableSize; step++) {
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
			if (style.night) {
				water[step] = {seen.x, seen.y, seen.z,
				               FlashlightAtNight(t * fogDistance, style.lightReach) * .65f};
				continue;
			}
			const float glow = Flashlight(t * fogDistance, style.lightReach) * 0.4f * seen.y;
			water[step] = {seen.x, seen.y, seen.z, std::max(glow, LeastGlow)};
		}
	}
} // namespace ps2
