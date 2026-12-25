// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Whether the map is made ready and drawn without gaps, and without doing it over and
// over; and whether the game notices slow motion.
#include "check.h"

#include <cmath>
#include <cstdlib>
#include <memory>

#include <Client/GameMap.h>
#include <Core/MemoryStream.h>

#include "../src/pace.h"
#include "../src/world_view.h"

using namespace ps2;
using spades::MakeVector3;
using spades::client::GameMap;

namespace {
	constexpr float Distance = 128.f;

	struct View {
		spades::Handle<GameMap> map;
		std::unique_ptr<SurfaceMap> surface;
		std::unique_ptr<Atmosphere> air{new Atmosphere()};
		std::unique_ptr<WorldView> world;

		explicit View(spades::Handle<GameMap> m) : map(std::move(m)) {
			surface.reset(new SurfaceMap(*map, spades::IntVector3(120, 150, 170)));
			surface->SetSunlight(true);
			SetFog(170);
			world.reset(new WorldView(*map, *surface));
			world->SetAtmosphere(*air);
		}
		void SetFog(int blue) {
			air->Set(Atmosphere::Style(), spades::IntVector3(120, 150, blue), Distance);
			air->SetWater(Atmosphere::Style(), Distance, 10.f);
		}
		/** Looks around from above the ground. Returns how many parts were made. */
		uint32_t Look(float x, float y, float up, float yaw, float pitch, int frames) {
			const float z = SurfaceMap::Top(surface->At(static_cast<int>(x), static_cast<int>(y))) - up;
			const Camera cam =
			  Camera::Look(MakeVector3(x, y, z),
			               MakeVector3(cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)),
			               0.55f, 1.4286f);
			const uint32_t before = world->GetNumMade();
			for (int i = 0; i < frames; i++)
				world->Prepare(cam, Distance, 0.f);
			return world->GetNumMade() - before;
		}
	};

	/** Many walls in a few flat colours. */
	spades::Handle<GameMap> MakeMaze() {
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++) {
				const bool wall = x % 8 == 0 || y % 7 == 0;
				for (int z = 0; z < 64; z++) {
					const bool solid = z >= 60 || (wall && z >= 35 && (x + y) % 5 && z % 9);
					map->Set(x, y, z, solid, (z / 6 % 2 ? 0x405060 : 0x8090a0) | (100U << 24), true);
				}
			}
		return map;
	}

	std::vector<uint32_t> Draw(View &view, HostGfx &gfx) {
		view.Look(104.f, 189.f, 12.f, 0.9f, 0.45f, 200);
		gfx.Clear();
		gfx.Scene(view.world->GetScene(), nullptr, 0);
		std::vector<uint32_t> picture;
		for (int y = 0; y < HostGfx::Height; y++)
			for (int x = 0; x < HostGfx::Width; x++)
				picture.push_back(gfx.At(x, y));
		return picture;
	}

	/** Blocks that come and go have to change the large faces that they are part of. */
	void CheckEdits(HostGfx &gfx, const std::string &out) {
		View view(MakeMaze());
		const auto before = Draw(view, gfx);
		srand(5);
		for (int i = 0; i < 1500; i++) {
			const int x = 106 + rand() % 60, y = 195 + rand() % 70, z = 30 + rand() % 30;
			const bool solid = !view.map->IsSolid(x, y, z);
			view.map->Set(x, y, z, solid, 0x2060c0 | (100U << 24));
		}
		for (int i = 0; i < 200; i++)
			view.surface->Update();
		const auto edited = Draw(view, gfx);
		gfx.Save(out + "/edits.ppm");
		View fresh(view.map);
		const auto expected = Draw(fresh, gfx);
		int changed = 0, wrong = 0;
		for (std::size_t i = 0; i < edited.size(); i++) {
			changed += edited[i] != before[i];
			wrong += edited[i] != expected[i];
		}
		std::printf("     edits change %d pixels, %d are wrong\n", changed, wrong);
		Check(changed > 10000 && wrong == 0, "digging and building shows, near and far");
	}

	void CheckPace() {
		Pace pace;
		uint32_t own = 5000;
		uint16_t server = 60000; // it soon starts again at 0
		const auto run = [&](float speed, int packets, unsigned connection = 1) {
			for (int i = 0; i < packets; i++) {
				own += 400;
				server += static_cast<uint16_t>(400 / speed + (i % 3 - 1) * 30);
				pace.Update(own);
				pace.Add(connection, server, own);
			}
		};
		run(1.f, 60);
		Check(pace.Get() == 1.f, "a console does not take anything for slow motion");
		run(0.4f, 60);
		Check(std::fabs(pace.Get() - 2.5f) < 0.2f, "an emulator at 40% speed is noticed");
		run(1.f, 60);
		Check(pace.Get() == 1.f, "and that it is fast again");
		run(0.5f, 60);
		run(1.f, 1, 2);
		Check(pace.Get() == 1.f, "another server starts from the beginning");
		run(0.5f, 60, 2);
		pace.Update(own + 30000);
		Check(pace.Get() == 1.f, "and nothing is made up without a server");
	}
} // namespace

void CheckWorld(const std::vector<unsigned char> &vxl, HostGfx &gfx, const std::string &out) {
	CheckPace();

	spades::MemoryStream stream(reinterpret_cast<const char *>(vxl.data()), vxl.size());
	const std::size_t memory = check::freeMemory;
	for (int which = 0; which < 2; which++) {
		// so little memory that not everything around the eye fits
		check::freeMemory = which ? 3700 << 10 : 3000 << 10;
		View view(which ? MakeMaze() : spades::Handle<GameMap>(GameMap::Load(&stream), false));
		const char *const name = which ? "maze" : "map";
		std::printf("     %s:\n", name);

		view.Look(100.f, 200.f, 2.f, 1.f, 0.f, 200);
		Check(view.Look(100.f, 200.f, 2.f, 1.f, 0.f, 100) == 0,
		      "nothing is made again and again while one stands still");
		view.SetFog(168);
		view.world->SetAtmosphere(*view.air);
		Check(view.Look(100.f, 200.f, 2.f, 1.f, 0.f, 10) == 0, "nor for a little less blue fog");
		view.SetFog(20);
		view.world->SetAtmosphere(*view.air);
		Check(view.Look(100.f, 200.f, 2.f, 1.f, 0.f, 1) > 0, "but it is for another colour");

		const int before = gfx.missingFaces;
		srand(3);
		for (int i = 0; i < 40; i++) {
			view.Look(rand() % 5120 * 0.1f, rand() % 5120 * 0.1f, i % 4 ? 1.7f : 1.f + i / 2,
			          rand() % 628 * 0.01f, (rand() % 200 - 100) * 0.012f, 2);
			gfx.Clear();
			gfx.Scene(view.world->GetScene(), nullptr, 0);
		}
		gfx.Save(out + "/" + name + ".ppm");
		Check(gfx.missingFaces == before, "no large face is left out for being too close");
	}
	check::freeMemory = memory;
	CheckEdits(gfx, out);
}
