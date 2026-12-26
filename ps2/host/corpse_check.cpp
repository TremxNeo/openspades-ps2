// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Checks that the bodies of dead players come to rest.

#include <cfenv>
#include <cmath>
#include <cstdio>
#include <memory>

#include <Client/GameMap.h>
#include <Client/GameProperties.h>
#include <Client/World.h>

#include "../src/corpse.h"
#include "../src/water.h"
#include "check.h"

using namespace ps2;
using spades::IntVector3;
using spades::MakeVector3;
using spades::SampleRandomFloat;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Player;
using spades::client::World;

namespace {
	enum class Ground { Flat, Stairs, Water };

	int Top(Ground ground, int x) {
		return ground == Ground::Flat ? 50 : ground == Ground::Stairs ? 40 + x / 2 % 16 : 63;
	}

	void CheckRest(Ground ground, const char *what) {
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++)
				for (int z = 0; z < 64; z++)
					map->Set(x, y, z, z >= Top(ground, x), 0x64808080, true);
		World world(std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075));
		world.SetMap(map);

		constexpr int Bodies = 60;
		constexpr float Time = 20.f, Frame = 1.f / 60.f;
		int resting = 0;
		float fastest = 0.f;
		for (int i = 0; i < Bodies; i++) {
			// the further from the corner of the map, the less exact a float is
			const float x = 300.f + SampleRandomFloat() * 180.f, y = 300.f + SampleRandomFloat() * 180.f;
			const Vector3 at = MakeVector3(x, y, Top(ground, static_cast<int>(x)) - 2.3f);
			world.SetPlayer(1, std::unique_ptr<Player>(new Player(world, 1, RIFLE_WEAPON, 0, at,
			                                                      IntVector3(0, 0, 0))));
			Player &player = *world.GetPlayer(1);
			player.SetPosition(at);
			const auto way = [] {
				const float angle = SampleRandomFloat() * 6.283f;
				return MakeVector3(cosf(angle), sinf(angle), 0.f);
			};
			player.SetOrientation(way());
			Corpses corpses;
			Corpse &body = corpses.Add(player);
			body.AddImpulse(way() * 3.5f);
			body.AddImpulse(way() * (SampleRandomFloat() * 8.f));

			Vector3 before = body.GetCenter();
			for (float time = 0.f; time < Time && !body.IsResting(); time += Frame) {
				if (time < Time - 2.f)
					before = body.GetCenter();
				body.Update(Frame, *map, WaterWaves(time));
			}
			resting += body.IsResting();
			if (!body.IsResting()) {
				const Vector3 moved = body.GetCenter() - before;
				fastest = std::max(fastest, std::hypot(moved.x, moved.y) / 2.f);
			}
		}
		std::printf("     %d of %d rest, the others move at up to %.2f blocks per second\n", resting,
		            Bodies, fastest);
		Check(ground == Ground::Water ? fastest < .15f : resting >= Bodies - 2 && fastest < .1f, what);
	}
} // namespace

void CheckCorpses() {
	// A PS2 cuts off what does not fit into a float, where a PC rounds. That once made bodies
	// slide for ever, on the console alone.
	for (const int rounding : {FE_TONEAREST, FE_TOWARDZERO}) {
		fesetround(rounding);
		const bool cut = rounding == FE_TOWARDZERO;
		CheckRest(Ground::Flat, cut ? "and with floats like a PS2's" : "bodies come to rest");
		CheckRest(Ground::Stairs, cut ? "on stairs, too, with those" : "also on stairs");
		CheckRest(Ground::Water, cut ? "and in water, with those" : "in water they stay in place");
		fesetround(FE_TONEAREST);
	}
}
