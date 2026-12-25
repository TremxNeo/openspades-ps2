// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Core/Math.h>

#include "assets.h"

namespace ps2 {
	/** Same meaning as `client::AudioParam`. */
	struct SoundParam {
		float volume = 1.f;
		/** The sound gets quieter beyond this many blocks. */
		float referenceDistance = 1.f;
	};

	class Audio {
	public:
		virtual ~Audio() {}

		/** Where the player's ears are. */
		void SetListener(spades::Vector3 eye, spades::Vector3 right) {
			this->eye = eye;
			this->right = right;
		}

		/** Ignores sounds from now on, or stops doing that. */
		void SetMuted(bool m) { muted = m; }

		/** A sound somewhere in the world. */
		void Play(SoundId id, spades::Vector3 position, SoundParam param = SoundParam()) {
			if (muted)
				return;
			const spades::Vector3 offset = position - eye;
			const float distance = offset.GetLength();
			// OpenAL's inverse distance model, which the desktop game uses
			float gain = param.volume;
			if (distance > param.referenceDistance)
				gain *= param.referenceDistance / distance;
			const float pan =
			  distance > 0.01f ? spades::Vector3::Dot(offset, right) / distance : 0.f;
			Start(id, gain, pan * 0.8f);
		}

		/** A sound that moves with the player; +x is to the right. */
		void PlayLocal(SoundId id, float x = 0.f, SoundParam param = SoundParam()) {
			if (!muted)
				Start(id, param.volume, x);
		}

	protected:
		/** `gain` may be above 1, which is as loud as 1. `pan` is -1 (left) to 1. */
		virtual void Start(SoundId id, float gain, float pan) = 0;

	private:
		bool muted = false;
		spades::Vector3 eye = spades::MakeVector3(0, 0, 0);
		spades::Vector3 right = spades::MakeVector3(1, 0, 0);
	};
} // namespace ps2
