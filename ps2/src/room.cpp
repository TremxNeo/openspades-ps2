// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "room.h"

#include <algorithm>
#include <cmath>

using namespace spades;

namespace ps2 {
	void Room::Clear() {
		std::fill(distances, distances + NumLooks, 0.f);
		std::fill(closed, closed + NumLooks, false);
	}

	void Room::Look(const client::GameMap &map, Vector3 ear) {
		const auto random = [] { return SampleRandomFloat() - SampleRandomFloat(); };
		Vector3 direction;
		direction.x = random();
		direction.y = random();
		direction.z = random();
		if (direction.GetPoweredLength() < 0.001f)
			return;
		direction = direction.Normalize();

		IntVector3 wall;
		distances[next] = 0.f;
		closed[next] = false;
		if (map.CastRay(ear, direction, MaxDistance, wall)) {
			distances[next] = (MakeVector3(wall) - ear).GetLength();
			closed[next] = map.CastRay(ear, -direction, MaxDistance, wall);
		}
		next = (next + 1) % NumLooks;
	}

	Echo Room::GetEcho() {
		static constexpr int Scales[ECHO_SIZES] = ECHO_SCALES;
		float sum = 0.f;
		int numWalls = 0, numClosed = 0;
		for (int i = 0; i < NumLooks; i++) {
			sum += distances[i];
			numWalls += distances[i] > 0.f;
			numClosed += closed[i];
		}
		Echo echo;
		echo.size = size;
		if (numWalls <= NumLooks / 4)
			return echo;

		// The desktop version sets how long the echo lasts. Here, that and all else that comes
		// with the size of a room are in one number.
		const float wanted =
		  sum / static_cast<float>(numWalls) * (static_cast<float>(ECHO_FULL_SCALE) / ECHO_FULL_BLOCKS);
		const auto misfit = [&](int i) {
			const float ratio = wanted / static_cast<float>(Scales[i]);
			return fmaxf(ratio, 1.f / ratio);
		};
		int best = 0;
		for (int i = 1; i < ECHO_SIZES; i++)
			if (misfit(i) < misfit(best))
				best = i;
		// a change is a short break in the echo, so not on every step
		if (misfit(size) > misfit(best) * 1.15f)
			size = best;
		echo.size = size;

		const float walls = static_cast<float>(numWalls) / NumLooks;
		const float between = static_cast<float>(numClosed) / NumLooks;
		const float early = walls * .25f;
		const float late = walls * walls * walls * walls * between * between * between * .34f;
		echo.amount = walls * .8f * sqrtf(early * early + late * late);
		return echo;
	}

	bool Room::IsBlocked(const client::GameMap &map, Vector3 ear, Vector3 sound) {
		// It is enough if any part of it can be seen. The desktop version tries 27.
		static constexpr float Around = .2f;
		for (int i = -1; i < 8; i++) {
			Vector3 to = sound;
			if (i >= 0) {
				to.x += (i & 1) ? Around : -Around;
				to.y += (i & 2) ? Around : -Around;
				to.z += (i & 4) ? Around : -Around;
			}
			const Vector3 way = to - ear;
			const float length = way.GetLength();
			IntVector3 wall;
			if (length < 0.01f || !map.CastRay(ear, way * (1.f / length), length, wall))
				return false;
		}
		return true;
	}
} // namespace ps2
