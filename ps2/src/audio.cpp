// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "audio.h"

using spades::Vector3;

namespace ps2 {
	void Audio::SetListener(Vector3 eye, Vector3 right) {
		this->eye = eye;
		this->right = right;
		if (!map)
			return;
		room.Look(*map, eye);
		// it changes slowly
		if (++steps % 16 == 0)
			SetEcho(room.GetEcho());
	}

	void Audio::SetMap(const spades::client::GameMap *newMap) {
		if (newMap == map)
			return;
		map = newMap;
		room.Clear();
		SetEcho(room.GetEcho());
	}

	void Audio::Play(SoundId id, Vector3 position, SoundParam param) {
		if (muted)
			return;
		const Vector3 offset = position - eye;
		const float distance = offset.GetLength();
		// OpenAL's inverse distance model, which the desktop game uses
		float gain = param.volume;
		if (distance > param.referenceDistance)
			gain *= param.referenceDistance / distance;
		if (gain < MinGain)
			return;
		const float pan = distance > 0.01f ? Vector3::Dot(offset, right) / distance : 0.f;
		Start(id, gain, pan * 0.8f,
		      map && Room::IsBlocked(*map, eye, position) ? Way::Blocked : Way::Clear);
	}
} // namespace ps2
