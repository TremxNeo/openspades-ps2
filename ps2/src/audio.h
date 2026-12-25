// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <Core/Math.h>

#include "assets.h"
#include "room.h"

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

		/** Where the player's ears are. To be called for every step of the game. */
		void SetListener(spades::Vector3 eye, spades::Vector3 right);

		/**
		 * What sounds echo from, and what is in their way. It must stay valid until the next
		 * call. Without a map there is neither.
		 */
		void SetMap(const spades::client::GameMap *newMap);

		/** Ignores sounds from now on, or stops doing that. */
		void SetMuted(bool m) { muted = m; }

		/** A sound somewhere in the world. */
		void Play(SoundId id, spades::Vector3 position, SoundParam param = SoundParam());

		/** A sound that moves with the player; +x is to the right. */
		void PlayLocal(SoundId id, float x = 0.f, SoundParam param = SoundParam()) {
			if (!muted)
				Start(id, param.volume, x, Way::Clear);
		}

		/** A sound that only tells the player something. */
		void PlayMessage(SoundId id, SoundParam param = SoundParam()) {
			if (!muted)
				Start(id, param.volume, 0.f, Way::Plain);
		}

	protected:
		/** How a sound gets to the ears. */
		enum class Way {
			Clear,
			/** Something is in between. */
			Blocked,
			/** It is not in the world, so it has no echo. */
			Plain
		};
		/** Quieter sounds are not played. */
		static constexpr float MinGain = 0.03f;

		/** `gain` may be above 1, which is as loud as 1. `pan` is -1 (left) to 1. */
		virtual void Start(SoundId id, float gain, float pan, Way way) = 0;
		virtual void SetEcho(const Echo &) {}

	private:
		bool muted = false;
		spades::Vector3 eye = spades::MakeVector3(0, 0, 0);
		spades::Vector3 right = spades::MakeVector3(1, 0, 0);
		const spades::client::GameMap *map = nullptr;
		Room room;
		int steps = 0;
	};
} // namespace ps2
