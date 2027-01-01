// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Whether the map is made ready and drawn without gaps, and without doing it over and
// over; and whether the game notices slow motion.
#include "check.h"

#include <cmath>
#include <cstdlib>
#include <memory>

#include <Client/CTFGameMode.h>
#include <Client/GameMap.h>
#include <Client/GameProperties.h>
#include <Client/Player.h>
#include <Client/World.h>
#include <Core/MemoryStream.h>
#include <Core/VoxelModel.h>

#include "../src/aim_assist.h"
#include "../src/effects.h"
#include "../src/bricks.h"
#include "../src/controls.h"
#include "../src/flashes.h"
#include "../src/flashlights.h"
#include "../src/pace.h"
#include "../src/shadow.h"
#include "../src/smoothing.h"
#include "../src/water.h"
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
		/** For the waves. */
		float time = 0.f;
		/** How far one can see. */
		float distance = Distance;

		explicit View(spades::Handle<GameMap> m) : map(std::move(m)) {
			surface.reset(new SurfaceMap(*map, spades::IntVector3(120, 150, 170)));
			surface->SetSunlight(true);
			SetFog(170);
			world.reset(new WorldView(*map, *surface));
			world->SetAtmosphere(*air);
		}
		void SetFog(int blue) {
			air->Set(Atmosphere::Style(), spades::IntVector3(120, 150, blue), distance);
			air->SetWater(Atmosphere::Style(), distance, 10.f);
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
				world->Prepare(cam, distance, time);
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
		gfx.Scene(view.world->GetScene(), Solids());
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

	/** One face that the GS cannot draw as it is can end up all over the picture. */
	void CheckFaces(HostGfx &gfx) {
		View view(MakeMaze());
		gfx.missingFaces = gfx.wrongPairs = 0;
		gfx.onlyCheck = true;
		srand(11);
		for (int i = 0; i < 3000; i++) {
			// a walk, so that not everything has to be made each time
			const float x = 60.f + static_cast<float>(i % 1000) * 0.13f, y = 200.f + rand() % 100 * 0.1f;
			view.Look(x, y, 2.3f + (rand() % 3 ? 0.f : 20.f), rand() % 628 * 0.01f,
			          (rand() % 280 - 140) * 0.01f, 2);
			gfx.Scene(view.world->GetScene(), Solids());
		}
		gfx.onlyCheck = false;
		std::printf("     faces out of the GS's reach: %d\n", gfx.missingFaces);
		Check(gfx.missingFaces == 0 && gfx.wrongPairs == 0, "VU1 only gets faces that the GS can draw");
		gfx.missingFaces = gfx.wrongPairs = 0;
	}

	/** A game and a server that is somewhere else, with everything that can happen between them. */
	struct Match {
		Pace pace;
		/** What has really passed, for the console's clock, and in the game, in seconds. */
		double now = 0., own = 100., game = 0.;
		/** How long a packet takes, and up to how much longer. */
		double delay = 0.05, jitter = 0.02;
		/** The server says something this often. */
		double interval = 0.5;
		unsigned connection = 1;
		/** Since `Start`: how far the game was ahead at most, and the pace of some of its seconds. */
		double ahead = 0., slowest = 1., fastest = 1.;

		void Start() { game = now, ahead = 0., slowest = fastest = 1.; }
		/** `speed` is that of the emulator: 1 for a console. */
		void Run(double seconds, double speed) {
			const double end = now + seconds;
			while (now < end) {
				if (now >= next) {
					onWay.push_back({now + delay + jitter * (rand() % 1000) * 0.001, now});
					next = now + interval;
				}
				for (std::size_t i = 0; i < onWay.size();) {
					if (onWay[i].arrives > now) {
						i++;
						continue;
					}
					// this one starts somewhere, and goes around after 65535
					pace.Add(connection, static_cast<uint16_t>(static_cast<int64_t>(onWay[i].sent * 1000.) + 60000),
					         Milliseconds());
					onWay.erase(onWay.begin() + static_cast<std::ptrdiff_t>(i));
				}
				const double frame = 1. / 60.;
				const double step = pace.Advance(static_cast<float>(frame), Milliseconds(), 0.1f);
				own += frame;
				now += frame / speed;
				game += step;
				inSecond += step;
				ahead = std::max(ahead, game - now);
				if (now - second >= 1.) {
					const double there = inSecond / (now - second);
					slowest = std::min(slowest, there);
					fastest = std::max(fastest, there);
					second = now;
					inSecond = 0.;
				}
			}
		}

	private:
		struct Packet {
			double arrives, sent;
		};
		std::vector<Packet> onWay;
		double next = 0., second = 0., inSecond = 0.;
		uint32_t Milliseconds() const { return static_cast<uint32_t>(own * 1000.); }
	};

	void CheckPace() {
		srand(3);
		{
			Match m;
			m.Run(120., 1.);
			std::printf("     a console: %.2f s ahead after 2 minutes, slowest second %.2f\n", m.game - m.now,
			            m.slowest);
			Check(m.pace.Get() == 1.f && m.slowest > 0.99 && std::fabs(m.game - m.now) < 0.1,
			      "a console does not take anything for slow motion");
			m.jitter = 0.4;
			m.Start();
			m.Run(300., 1.);
			std::printf("     a bad network: %.2f s ahead after 5 minutes, slowest second %.2f\n",
			            m.game - m.now, m.slowest);
			Check(m.slowest > 0.9 && std::fabs(m.game - m.now) < 1., "nor on a bad network");
			// nothing comes for 3 seconds, and then all at once; and later everything takes longer
			m.jitter = 0.05;
			m.Start();
			for (int i = 0; i < 5; i++) {
				m.delay = 3.;
				m.Run(0.6, 1.);
				m.delay = 0.05;
				m.Run(10., 1.);
			}
			m.delay = 0.7;
			m.Run(60., 1.);
			std::printf("     hiccups: %.2f s ahead, slowest second %.2f\n", m.game - m.now, m.slowest);
			Check(m.slowest > 0.8 && std::fabs(m.game - m.now) < 1., "and hiccups hardly slow it down");
			m.interval = 1000.;
			m.Run(40., 1.);
			Check(m.pace.Get() == 1.f, "nothing is made up without a server");
		}
		{
			Match m;
			m.Run(20., 0.4);
			Check(std::fabs(m.pace.Get() - 2.5f) < 0.2f, "an emulator at 40% speed is noticed");
			m.Start();
			m.Run(30., 0.4);
			std::printf("     40%% speed: %.2f s ahead after 30 s\n", m.game - m.now);
			Check(std::fabs(m.game - m.now) < 2., "and the game goes as fast as the server");
			m.Run(20., 1.);
			Check(m.pace.Get() == 1.f, "and that it is fast again");
			m.Run(20., 0.5);
			m.connection = 2;
			m.Run(0.6, 1.);
			Check(m.pace.Get() == 1.f, "another server starts from the beginning");
		}
		for (const double packets : {0.06, 0.5}) {
			// An emulator that is slower and faster again all the time, on a server where much
			// happens, and on a quiet one. Nobody may see the player run or shoot too fast.
			Match m;
			m.interval = packets;
			m.Run(10., 1.);
			m.Start();
			for (int i = 0; i < 150; i++)
				m.Run(0.3 + rand() % 2000 * 0.001, 0.5 + rand() % 500 * 0.001);
			std::printf("     50 to 100%% speed, packets every %.2f s: fastest second %.2f, slowest %.2f, "
			            "%.2f s ahead in the end\n",
			            packets, m.fastest, m.slowest, m.game - m.now);
			Check(m.fastest < (packets < 0.1 ? 1.2 : 1.5) && m.game - m.now > -10. && m.ahead < .5,
			      "an uneven emulator makes nobody too fast");
		}
		for (const double speed : {1.05, 1.3, 2., 3., 5.}) {
			// fast-forward, all the time and then only now and then
			Match m;
			m.Run(10., 1.);
			m.Start();
			m.Run(60., speed);
			const double most = m.ahead, after = m.game - m.now;
			m.Start();
			for (int i = 0; i < 20; i++) {
				m.Run(1.5, speed);
				m.Run(3., 1.);
			}
			std::printf("     %.2f times as fast: at most %.2f s ahead, %.2f after a minute; now and then: %.2f, %.2f\n",
			            speed, most, after, m.ahead, m.game - m.now);
			Check(most < 4. && after < 2.5 && m.ahead < 5. && m.game - m.now < 3.,
			      "fast-forward does not make the game faster online");
		}
	}

	void CheckSmoothing() {
		// a graphics chip that needs `each` milliseconds for one sample, and 1 for the rest
		const auto run = [](SmoothingControl &control, float each, float seconds, int faces = 5000,
		                    float pace = 1.f) {
			int changes = 0;
			for (float t = 0.f; t < seconds; t += 1.f / 60.f) {
				const int before = control.GetSamples();
				control.Update(0.005f, (1.f + each * before) * 0.001f, 1.f / 60.f, faces, pace);
				changes += control.GetSamples() != before;
			}
			return changes;
		};
		SmoothingControl control(4, 8);
		run(control, 1.5f, 2.f);
		Check(control.GetSamples() == 8, "a view with little in it soon gets the smoothest edges");
		run(control, 3.f, 2.f);
		Check(control.GetSamples() == 4, "and fewer samples as soon as they take too long");
		Check(run(control, 3.f, 60.f) == 0, "it does not go back and forth");
		SmoothingControl phone(2, 8);
		phone.SetEmulated(true);
		run(phone, 0.f, 5.f);
		const int most = phone.GetSamples();
		run(phone, 0.f, 5.f, 30000);
		Check(most == 6 && phone.GetSamples() == 2, "an emulator gets as much as a phone can draw");
		run(phone, 0.f, 12.f, 5000, 1.5f);
		Check(phone.GetSamples() == 1, "and less if it is too slow");
	}

	/** The light has to fall where it should, and nowhere else. */
	void CheckFlashlights(HostGfx &gfx, const Assets &assets, const std::string &out) {
		using spades::Vector3;
		using spades::client::Player;
		using spades::client::World;
		// flat ground, a wall with steps in front of it, and another one to hide behind
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++) {
				const int top = x == 120 ? 46 : x > 115 && x < 120 && y > 105 ? 58 - (x - 116) : 58;
				const bool screen = x == 104 && y >= 84 && y < 92;
				for (int z = 0; z < 64; z++)
					map->Set(x, y, z, z >= (screen ? 50 : top), 0x507080 | (100U << 24), true);
			}
		View view(map);
		World world(std::make_shared<spades::client::GameProperties>(
		  spades::ProtocolVersion::v075));
		world.SetMap(map);
		auto put = [&](int id, Vector3 at, Vector3 front) {
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(
			                      world, id, RIFLE_WEAPON, 0, at, spades::IntVector3(0, 0, 0))));
			world.GetPlayer(id)->SetPosition(at);
			world.GetPlayer(id)->SetOrientation(front.Normalize());
		};
		const Camera cam =
		  Camera::Look(MakeVector3(92.f, 99.f, 53.f), MakeVector3(1.f, 0.05f, 0.1f).Normalize(),
		               0.55f, 1.4286f);
		for (int i = 0; i < 200; i++)
			view.world->Prepare(cam, Distance, 0.f);
		const Bodies bodies(assets);
		Corpses corpses;
		// how much brighter the picture is at a place on the map
		std::vector<uint32_t> before;
		auto shot = [&](Flashlights &lights, const char *name) {
			gfx.Clear();
			gfx.Scene(view.world->GetScene(), Solids());
			before.clear();
			for (int y = 0; y < HostGfx::Height; y++)
				for (int x = 0; x < HostGfx::Width; x++)
					before.push_back(gfx.At(x, y));
			for (int i = 0; i < 60; i++)
				lights.Update(1.f / 60.f);
			std::vector<SolidVertex> lit;
			lights.AddTriangles(lit, cam, world, *view.air, -1, gfx.CanHideLight());
			gfx.Shine(lit.data(), static_cast<int>(lit.size()));
			lights.DrawLamps(gfx, cam, {world, bodies, corpses, -1}, *view.air);
			gfx.Save(out + "/" + name + ".ppm");
		};
		auto gain = [&](Vector3 at) {
			float x, y;
			cam.ViewToScreen(cam.ToView(at), x, y);
			const int i = static_cast<int>(x), j = static_cast<int>(y);
			if (i < 0 || j < 0 || i >= HostGfx::Width || j >= HostGfx::Height)
				return -1.f;
			return static_cast<float>(gfx.At(i, j) & 255) /
			         static_cast<float>(before[static_cast<std::size_t>(j * HostGfx::Width + i)] & 255) -
			       1.f;
		};
		Flashlights lights;
		lights.Switch(3, true);
		put(3, MakeVector3(106.f, 100.f, 55.7f), MakeVector3(1, 0, 0));
		shot(lights, "flashlight_wall");
		const float middle = gain(MakeVector3(120.f, 100.f, 55.5f)),
		            edge = gain(MakeVector3(120.f, 95.f, 55.5f)),
		            ground = gain(MakeVector3(113.f, 100.f, 58.f)),
		            away = gain(MakeVector3(120.f, 84.f, 52.f)),
		            closer = gain(MakeVector3(103.f, 102.f, 58.f));
		std::printf("     light: middle %.2f, beside it %.2f, ground %.2f, far beside %.2f, behind %.2f\n",
		            middle, edge, ground, away, closer);
		Check(middle > 0.5f && edge > 0.05f && edge < middle && ground > 0.05f && away == 0.f &&
		        closer == 0.f,
		      "somebody's flashlight shines on what is in front of it");
		put(3, MakeVector3(106.f, 100.f, 55.7f), MakeVector3(1, 1, 0.1f));
		shot(lights, "flashlight_steps");
		put(3, MakeVector3(110.f, 88.f, 55.7f), MakeVector3(-1, 0, 0));
		shot(lights, "flashlight_hidden");
		const float screen = gain(MakeVector3(104.f, 91.5f, 55.f));
		std::printf("     behind a wall: %.2f\n", screen);
		Check(screen == 0.f, "but not through a wall");
		put(3, MakeVector3(110.f, 101.f, 55.7f), MakeVector3(-1, -0.1f, -0.1f));
		Flashlights::Beam blue;
		blue.color[0] = blue.color[1] = 20;
		blue.color[2] = 255;
		lights.SetBeam(3, blue);
		shot(lights, "flashlight_lamp");
		const float lamp = gain(MakeVector3(109.6f, 101.f, 55.5f));
		Check(lamp > 0.3f, "and one sees the lamp");
		// somebody halfway between that lamp and the eye, and then beside that line
		const Vector3 between = MakeVector3(101.f, 100.f, 54.3f);
		put(5, between, MakeVector3(1, 0, 0));
		shot(lights, "flashlight_behind_player");
		const float behindPlayer = gain(MakeVector3(109.6f, 101.f, 55.5f));
		put(5, between + MakeVector3(0.f, 4.f, 0.f), MakeVector3(1, 0, 0));
		shot(lights, "flashlight_beside_player");
		const float besidePlayer = gain(MakeVector3(109.6f, 101.f, 55.5f));
		world.SetPlayer(5, nullptr);
		std::printf("     the lamp behind a player: %.2f, beside one: %.2f\n", behindPlayer,
		            besidePlayer);
		Check(behindPlayer < 0.05f && besidePlayer > 0.3f, "a player in front of the lamp hides it");
		// the same for a dead body and for a tent, by the lines that cross them or pass above
		{
			put(5, between, MakeVector3(1, 0, 0));
			corpses.Add(*world.GetPlayer(5));
			world.SetPlayer(5, nullptr);
			const auto across = [&](Vector3 middle) {
				return bodies.IsInWay(world, corpses, middle - MakeVector3(0.f, 5.f, 0.f),
				                      middle + MakeVector3(0.f, 5.f, 0.f), -1, -1);
			};
			const Vector3 body = corpses.Find(5)->GetCenter();
			Check(across(body) && !across(body - MakeVector3(0.f, 0.f, 4.f)),
			      "so does a dead body");
			corpses.Clear();
			std::unique_ptr<spades::client::CTFGameMode> ctf(new spades::client::CTFGameMode());
			const Vector3 base = MakeVector3(60.f, 100.f, 58.f);
			for (int i = 0; i < 2; i++) {
				ctf->GetTeam(i).basePos = base + MakeVector3(20.f * i, 0.f, 0.f);
				ctf->GetTeam(i).flagPos = MakeVector3(20.f * i, 20.f, 58.f);
				ctf->GetTeam(i).hasIntel = false;
			}
			world.SetMode(std::move(ctf));
			const bool through = across(base - MakeVector3(0.f, 0.f, 0.5f)),
			           over = across(base - MakeVector3(0.f, 0.f, 6.f));
			Check(through && !over, "and a tent");
			world.SetMode(nullptr);
		}
		lights.Switch(3, false);
		shot(lights, "flashlight_off");
		Check(gain(MakeVector3(109.6f, 101.f, 55.5f)) == 0.f && lights.CountLit() == 0,
		      "until it is off again");
		blue.flicker = 128;
		lights.SetBeam(Flashlights::Everybody, blue);
		lights.Switch(4, true);
		int dark = 0;
		for (int i = 0; i < 60000; i++) {
			lights.Update(1.f / 60.f);
			dark += lights.IsDark(4);
		}
		std::printf("     flickering: dark for %.0f%% of the time\n", dark / 600.f);
		Check(dark > 12000 && dark < 18000, "a flickering one is dark as often as the server says");
	}

	/** Only for enemies that one can see, and only while the crosshair is close to them. */
	/** What the GS gets for fragments, against the camera that everything else uses. */
	void CheckDots() {
		using spades::Vector3;
		const Vector3 eye = MakeVector3(100.3f, 200.7f, 40.2f);
		const Vector3 front = MakeVector3(0.5f, -0.7f, 0.3f).Normalize();
		const Camera cam = Camera::Look(eye, front, 0.6f, ViewW / static_cast<float>(ViewH));
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		air->Set(Atmosphere::Style(), spades::IntVector3(120, 150, 170), Distance);
		const DotView view(cam, *air, ViewW, ViewH, 1000.f, WorldDepth * 65535.f, 65535.f);
		int wrong = 0, shown = 0;
		alignas(16) uint64_t words[4];
		for (int i = 0; i < 20000; i++) {
			auto any = [] { return spades::SampleRandomFloat() * 2.f - 1.f; };
			Dot dot = {};
			const Vector3 at = eye + MakeVector3(any(), any(), any()) * (i & 1 ? 3.f : 60.f);
			dot.x = at.x, dot.y = at.y, dot.z = at.z;
			dot.radius = 0.1f;
			dot.r = 200.f, dot.g = 100.f, dot.b = 50.f;
			dot.timeLeft = 0.5f;
			const Vector3 v = cam.ToView(at);
			const bool isShown = view.Draw(&dot, 1, words) == 1;
			const float beside = std::max(fabsf(v.x) / cam.tanX, fabsf(v.y) / cam.tanY) / v.z;
			if (v.z < 0.199f || beside > 1.21f) {
				wrong += isShown;
				continue;
			}
			if (v.z < 0.201f || beside > 1.19f)
				continue;
			if (!isShown) {
				wrong++;
				continue;
			}
			shown++;
			float x, y;
			cam.ViewToScreen(v, x, y);
			auto part = [&](int word, int shift) { return ((words[word] >> shift) & 0xffff) / 16.f - 1000.f; };
			const float half = std::max(std::min(0.1f / v.z, 0.05f) * ViewW * 0.5f / cam.tanX, 1.f);
			wrong += fabsf((part(2, 0) + part(3, 0)) * 0.5f - x) > 0.2f ||
			         fabsf((part(2, 16) + part(3, 16)) * 0.5f - y) > 0.2f ||
			         fabsf((part(3, 0) - part(2, 0)) * 0.5f - half) > 0.1f ||
			         fabsf((words[3] >> 32) / 65535.f - std::min(WorldDepth / v.z, 1.f)) > 0.001f;
			const float dx = at.x - eye.x, dy = at.y - eye.y;
			const uint32_t want = air->Fog(RGBA(200, 100, 50, 64), sqrtf(dx * dx + dy * dy));
			for (int k = 0; k < 32; k += 8)
				wrong += std::abs(static_cast<int>((words[0] >> k) & 255) - static_cast<int>((want >> k) & 255)) > 2;
		}
		std::printf("     %d dots in the picture\n", shown);
		Check(wrong == 0 && shown > 1000, "fragments are where the camera sees them, in the fog");

		Dot dot = {};
		dot.x = dot.y = dot.z = 10.5f;
		dot.velocityX = 6.f, dot.velocityZ = -3.f;
		dot.gravity = 1.f, dot.drag = 0.5f, dot.timeLeft = 1.f;
		const DotStep step(1.f / 60.f);
		int steps = 0;
		while (MoveDot(dot, step))
			steps++;
		Check(steps == 5 && fabsf(dot.x - 10.99f) < 0.01f && dot.velocityX < 5.9f && dot.velocityZ > -0.5f &&
		        fabsf(dot.timeLeft - 1.f + 5.f / 60.f) < 0.001f,
		      "they fly on until they leave their block");
	}

	/** Fragments that nothing holds, on a flat map. */
	void CheckFragments() {
		using spades::Vector3;
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 64; x++)
			for (int y = 0; y < 64; y++)
				for (int z = 40; z < 64; z++)
					map->Set(x, y, z, true, 0xff808080, true);
		SurfaceMap surface(*map, spades::IntVector3(120, 150, 170));
		std::unique_ptr<Effects> effects(new Effects(*map, surface));
		Camera cam;
		cam.x = cam.y = 30.f;
		cam.z = 36.f;
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		ModelRenderer renderer(cam, *air);
		effects->DrawFalling(renderer, cam);
		auto dots = [&] {
			Solids solids = {};
			effects->AddPieces(solids);
			return std::vector<Dot>(solids.dots, solids.dots + solids.dotCount);
		};
		for (int i = 0; i < 9; i++)
			effects->BlockDestroyFragments(spades::IntVector3::Make(30 + i % 3, 30 + i / 3, 38), 0x808080);
		const std::size_t thrown = dots().size();
		Check(thrown == 9 * 11, "each block of a hole comes apart");
		int resting = 0, below = 0;
		for (int i = 0; i < 110; i++)
			effects->Update(1.f / 60.f);
		for (const Dot &d : dots()) {
			resting += d.gravity == 0.f;
			below += d.z >= 40.f;
		}
		std::printf("     %d of %d lie on the ground\n", resting, static_cast<int>(dots().size()));
		Check(below == 0 && resting > static_cast<int>(dots().size()) * 17 / 20 && dots().size() > 80,
		      "they fall on the ground and lie there");
		for (int x = 28; x < 36; x++)
			for (int y = 28; y < 36; y++)
				map->Set(x, y, 40, false, 0, true);
		for (int x = 28; x < 36; x += 2)
			for (int y = 28; y < 36; y += 2)
				effects->BlockDestroyFragments(spades::IntVector3::Make(x, y, 40), 0x808080);
		effects->Update(1.f / 60.f);
		int floating = 0;
		for (const Dot &d : dots())
			floating += d.gravity == 0.f && d.x >= 28.f && d.x < 36.f && d.y >= 28.f && d.y < 36.f;
		Check(floating == 0, "and fall on when the ground is gone");
		for (int i = 0; i < 200; i++)
			effects->Update(1.f / 60.f);
		for (int i = 0; i < 20; i++)
			effects->SetBusy(.016f);
		effects->BlockDestroyFragments(spades::IntVector3::Make(20, 20, 38), 0x808080);
		const std::size_t few = dots().size();
		for (int i = 0; i < 100; i++)
			effects->SetBusy(.009f);
		effects->BlockDestroyFragments(spades::IntVector3::Make(20, 20, 38), 0x808080);
		Check(few < 5 && dots().size() == few + 11, "there are fewer while the console is busy");
		for (int i = 0; i < 20; i++)
			effects->Explosion(MakeVector3(30.f, 30.f, 38.f));
		for (int i = 0; i < 40; i++)
			effects->BlockDestroyFragments(spades::IntVector3::Make(30, 30, 30), 0x808080);
		Check(dots().size() == 1024, "there is a limit");
		for (int i = 0; i < 300; i++)
			effects->Update(1.f / 60.f);
		Check(dots().empty(), "and nothing stays forever");

		// a player who lands in water, with an eye above it
		for (int x = 0; x < 64; x++)
			for (int y = 0; y < 64; y++)
				for (int z = 40; z < 63; z++)
					map->Set(x, y, z, false, 0, true);
		const Vector3 feet = MakeVector3(30.f, 30.f, 62.7f);
		cam.z = 60.75f;
		effects->DrawFalling(renderer, cam);
		effects->Splash(feet, .5f, Effects::AroundPlayer);
		const std::size_t drops = dots().size();
		float closest = 1.e+6f, highest = 64.f;
		for (int i = 0; i < 90; i++) {
			effects->Update(1.f / 60.f);
			for (const Dot &d : dots()) {
				closest = std::min(closest, std::hypot(d.x - feet.x, d.y - feet.y));
				highest = std::min(highest, d.z);
			}
		}
		std::printf("     %d drops up to %.2f blocks high, and %.2f away\n", static_cast<int>(drops),
		            feet.z - highest, closest);
		Check(drops == 16 && closest > .99f && highest < 62.f && dots().empty(),
		      "water splashes up around a player, and not in front of the eyes");
	}

	/** Something that loses its hold, on the same kind of map. */
	void CheckCollapse() {
		using spades::IntVector3;
		using spades::Vector3;
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 64; x++)
			for (int y = 0; y < 64; y++)
				for (int z = 40; z < 64; z++)
					map->Set(x, y, z, true, 0xff808080, true);
		SurfaceMap surface(*map, IntVector3(120, 150, 170));
		std::unique_ptr<Effects> effects(new Effects(*map, surface));
		Camera cam;
		cam.x = cam.y = 10.f;
		cam.z = 36.f;
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		air->Set(Atmosphere::Style(), IntVector3(120, 150, 170), Distance);
		auto bricks = [&] {
			Solids solids = {};
			effects->AddPieces(solids);
			return std::vector<Brick>(solids.bricks, solids.bricks + solids.brickCount);
		};
		auto models = [&] {
			ModelRenderer renderer(cam, *air);
			effects->DrawFalling(renderer, Camera::Look(MakeVector3(10.f, 10.f, 30.f), MakeVector3(1.f, 1.f, 0.f).Normalize(), 1.f, 1.f));
			ModelRenderer look(Camera::Look(MakeVector3(10.f, 10.f, 30.f), MakeVector3(1.f, 1.f, 0.f).Normalize(), 1.f, 1.f), *air);
			effects->DrawFalling(look, cam);
			return look.Get().batchCount;
		};
		std::vector<IntVector3> tower;
		for (int x = 0; x < 9; x++)
			for (int y = 0; y < 9; y++)
				for (int z = 0; z < 20; z++)
					if (x == 0 || y == 0 || x == 8 || y == 8)
						tower.push_back(IntVector3::Make(28 + x, 28 + y, 18 + z));
		effects->Fall(tower);
		int first = -1, last = -1, most = 0, below = 0, moving = 0;
		for (int i = 0; i < 240; i++) {
			const bool falls = models() > 0;
			effects->Update(1.f / 60.f);
			const std::vector<Brick> now = bricks();
			if (!now.empty() && first < 0)
				first = i;
			if (falls)
				last = i;
			most = std::max(most, static_cast<int>(now.size()));
			for (const Brick &b : now)
				below += b.z > 40.f;
			if (i == 200)
				for (const Brick &b : now)
					moving += b.gravity != 0.f;
		}
		std::printf("     first bricks after %d frames, the last chunk after %d, %d bricks\n", first, last,
		            most);
		Check(first > 10 && first < 40 && last > first + 15 && last < 120,
		      "a tower comes down from its foot to its top");
		Check(most > 120 && most <= Bricks::Max && !below && moving < 5, "its bricks lie on the ground");

		// each side of a brick has to be where it is for any other camera
		const Vector3 eye = MakeVector3(100.3f, 200.7f, 40.2f);
		const Camera view = Camera::Look(eye, MakeVector3(0.5f, -0.7f, 0.3f).Normalize(), 0.6f, 4.f / 3.f);
		const BrickView drawn(view, *air, ViewW, ViewH, 1000.f, WorldDepth * 65535.f, 65535.f);
		int wrong = 0, shown = 0;
		for (int i = 0; i < 4000; i++) {
			auto any = [] { return spades::SampleRandomFloat() * 2.f - 1.f; };
			alignas(16) Brick b = {};
			const Vector3 at = eye + MakeVector3(any(), any(), any()) * (i & 1 ? 4.f : 40.f);
			const Vector3 x = MakeVector3(any(), any(), any()).Normalize(),
			              y = Vector3::Cross(x, MakeVector3(any(), any(), any())).Normalize(),
			              z = Vector3::Cross(x, y);
			b.x = at.x, b.y = at.y, b.z = at.z, b.timeLeft = 2.f;
			for (int k = 0; k < 3; k++) {
				b.axisX[k] = k == 0 ? x.x : k == 1 ? x.y : x.z;
				b.axisY[k] = k == 0 ? y.x : k == 1 ? y.y : y.z;
			}
			b.half[0] = .1f, b.half[1] = .3f, b.half[2] = .2f;
			b.reach = .374f;
			b.r = b.g = b.b = 200.f;
			alignas(16) uint64_t words[BrickView::Words];
			if (!drawn.Draw(&b, 1, 0, words))
				continue;
			shown++;
			// the corner that is the closest, and the one of the hexagon after it
			const Vector3 way = eye - at;
			const float sx = Vector3::Dot(x, way) < 0.f ? -.1f : .1f, sy = Vector3::Dot(y, way) < 0.f ? -.3f : .3f,
			            sz = Vector3::Dot(z, way) < 0.f ? -.2f : .2f;
			const Vector3 corners[7] = {x * sx + y * sy + z * sz, x * sx + y * sy - z * sz, x * sx - y * sy - z * sz,
			                            x * sx - y * sy + z * sz, x * -sx - y * sy + z * sz,
			                            x * -sx + y * sy + z * sz, x * -sx + y * sy - z * sz};
			const int places[7] = {2, 3, 4, 5, 7, 8, 10};
			for (int k = 0; k < 7; k++) {
				float px, py;
				view.ViewToScreen(view.ToView(at + corners[k]), px, py);
				const uint64_t w = words[places[k]];
				wrong += fabsf((w & 0xffff) / 16.f - 1000.f - px) > .3f ||
				         fabsf(((w >> 16) & 0xffff) / 16.f - 1000.f - py) > .3f;
			}
			wrong += words[3] != words[11];
		}
		std::printf("     %d bricks in the picture\n", shown);
		Check(wrong == 0 && shown > 300, "bricks are where the camera sees them");
	}

	/** The axes of a brick must stay 1 long, or it covers the sky. */
	void CheckRolling() {
		using spades::IntVector3;
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 64; x++)
			for (int y = 0; y < 64; y++)
				for (int z = 40; z < 64; z++)
					map->Set(x, y, z, true, 0xff808080, true);
		SurfaceMap surface(*map, IntVector3(120, 150, 170));
		std::unique_ptr<Bricks> bricks(new Bricks(*map, surface));
		float longest = 0.f, shortest = 1.f;
		for (int i = 0; i < 300; i++) {
			if (i % 30 == 0) // thin ones, such as shells, roll the fastest
				bricks->Add(MakeVector3(10.f, 30.f, 38.f), MakeVector3(3.f + i * .1f, i % 7 - 3.f, 9.f),
				            MakeVector3(.03f, .09f, .03f), 0xffffff, 9.f);
			bricks->Update(1.f / 30.f, nullptr, [](const Brick &, Bricks::Event) {});
			for (int k = 0; k < bricks->GetCount(); k++)
				for (const float *axis : {bricks->Get()[k].axisX, bricks->Get()[k].axisY}) {
					const float length = MakeVector3(axis[0], axis[1], axis[2]).GetLength();
					longest = std::max(longest, length);
					shortest = std::min(shortest, length);
				}
		}
		std::printf("     axes from %.2f to %.2f long\n", shortest, longest);
		Check(shortest > .7f && longest < 1.2f, "a shell that rolls quickly keeps its size");
	}

	/** The light of an explosion next to a wall. */
	void CheckFlashes() {
		using spades::IntVector3;
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 64; x++)
			for (int y = 0; y < 64; y++)
				for (int z = x == 34 ? 30 : 40; z < 64; z++)
					map->Set(x, y, z, true, 0xff808080, true);
		SurfaceMap surface(*map, IntVector3(120, 150, 170));
		Flashes flashes;
		surface.SetLamps(&flashes, nullptr);
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		air->Set(Atmosphere::Style(), IntVector3(120, 150, 170), Distance);
		const Camera front = Camera::Look(MakeVector3(20.f, 30.f, 36.f), MakeVector3(1.f, 0.f, 0.f), .7f, 4.f / 3.f),
		             behind = Camera::Look(MakeVector3(50.f, 30.f, 36.f), MakeVector3(-1.f, 0.f, 0.f), .7f, 4.f / 3.f);
		auto count = [&](const Camera &cam, bool canHide) {
			std::vector<SolidVertex> lit;
			flashes.AddTriangles(lit, *map, surface, cam, *air, canHide);
			return static_cast<int>(lit.size()) / 3;
		};
		const spades::Vector3 place = MakeVector3(30.f, 30.f, 38.f);
		const float before = surface.LightAt(place).x;
		flashes.Add(MakeVector3(30.5f, 30.5f, 38.5f), 10.f, 2.f, .4f);
		const int inFront = count(front, true);
		const float bright = surface.LightAt(place).x;
		std::printf("     %d triangles, light %.2f, before %.2f\n", inFront, bright, before);
		Check(inFront > 150 && inFront <= 1024 && bright > before + 1.f,
		      "an explosion lights up the ground, the wall and people");
		flashes.Clear();
		flashes.Add(MakeVector3(30.5f, 30.5f, 38.5f), 10.f, 2.f, .4f);
		Check(count(behind, false) == 0, "but nothing behind the wall");
		for (int i = 0; i < 26; i++)
			flashes.Update(1.f / 60.f);
		Check(count(front, true) == 0 && surface.LightAt(place).x == before, "and it is over soon");
	}

	/** The quick ray for lights must agree with the one for shots. */
	void CheckFindWall(const GameMap &map) {
		using spades::SampleRandomFloat;
		int hits = 0, wrong = 0;
		for (int i = 0; i < 4000; i++) {
			const spades::Vector3 from =
			  MakeVector3(SampleRandomFloat() * 512.f, SampleRandomFloat() * 512.f,
			              SampleRandomFloat() * 64.f);
			const spades::Vector3 way = MakeVector3(SampleRandomFloat() - .5f, SampleRandomFloat() - .5f,
			              SampleRandomFloat() - .5f) * (SampleRandomFloat() * 80.f);
			const int steps = static_cast<int>(fabsf(way.x) + fabsf(way.y) + fabsf(way.z)) + 3;
			auto usual = map.CastRay2(from, way, steps);
			const auto quick = FindWall(map, from, way);
			if (usual.hit && !usual.startSolid &&
			    (usual.hitPos - from).GetLength() > way.GetLength())
				usual.hit = false; // beyond the end
			hits += quick.hit && !quick.startSolid;
			// they may disagree where a ray goes through the edge of a block
			wrong += quick.hit != usual.hit ||
			         (quick.hit && ((quick.hitPos - usual.hitPos).GetLength() > .02f ||
			                        !(quick.normal == usual.normal)));
		}
		std::printf("     %d hits, %d differ\n", hits, wrong);
		Check(hits > 300 && wrong <= 4, "light finds the same walls as shots");
	}

	void CheckTurning() {
		using spades::Vector3;
		using spades::client::Player;
		using spades::client::World;
		World world(std::make_shared<spades::client::GameProperties>(
		  spades::ProtocolVersion::v075));
		world.SetMap(spades::Handle<GameMap>::New());
		const Vector3 at = MakeVector3(100.5f, 100.5f, 30.5f);
		for (int id = 0; id < 2; id++) {
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(
			                      world, id, RIFLE_WEAPON, 0, at, spades::IntVector3(0, 0, 0))));
			world.GetPlayer(id)->SetPosition(at);
			world.GetPlayer(id)->SetOrientation(MakeVector3(0, 1, 0));
		}
		world.SetLocalPlayerIndex(0);
		Player &local = *world.GetPlayer(0), &other = *world.GetPlayer(1);
		Check(other.GetSmoothFront().y == 1.f, "others look where the first report says");
		local.SetOrientation(MakeVector3(1, 0, 0));
		other.SetOrientation(MakeVector3(1, 0, 0));
		Check(local.GetSmoothFront().x == 1.f && other.GetSmoothFront().x == 0.f,
		      "then they do not turn at once, but the player does");
		float last = 0.f;
		bool isSmooth = true;
		for (int i = 0; i < 60; i++) {
			other.UpdateSmoothFront(1.f / 60.f);
			const Vector3 front = other.GetSmoothFront();
			isSmooth &= front.x > last && front.x < last + 0.13f &&
			            fabsf(front.GetLength() - 1.f) < 0.001f;
			last = front.x;
			if (i == 11) // 0.2 s
				Check(front.x > 0.7f && front.x < 0.95f, "most of it takes a fifth of a second");
		}
		Check(isSmooth && last > 0.999f, "they turn smoothly");
		const spades::AABB3 arms = other.GetHitBoxes().limbs[2].GetBoundingAABB();
		Check(arms.max.y - arms.min.y > 1.1f && arms.max.x - arms.min.x < 0.4f,
		      "and a shot hits what one sees");
		other.SetOrientation(MakeVector3(-1, 0, 0));
		other.UpdateSmoothFront(1.f / 60.f);
		Check(other.GetSmoothFront().x == -1.f, "turning right around needs no way there");
		other.SetOrientation(MakeVector3(0, 0, 0));
		for (int i = 0; i < 60; i++)
			other.UpdateSmoothFront(1.f / 60.f);
		Check(other.GetSmoothFront().x == -1.f, "a report without a direction changes nothing");
	}

	void CheckAimAssist() {
		using spades::Vector3;
		using spades::client::Player;
		using spades::client::World;
		auto map = spades::Handle<GameMap>::New();
		World world(std::make_shared<spades::client::GameProperties>(
		  spades::ProtocolVersion::v075));
		world.SetMap(map);
		const Vector3 eye = MakeVector3(100.5f, 100.5f, 30.5f);
		auto put = [&](int id, int team, Vector3 at) {
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(
			                      world, id, RIFLE_WEAPON, team, at, spades::IntVector3(0, 0, 0))));
			world.GetPlayer(id)->SetPosition(at);
		};
		put(0, 0, eye);
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		Check(air->GetFog(0.f).g == 0.f && air->GetFog(1000.f).g == 0.f,
		      "nobody is seen before the first picture");
		air->Set(Atmosphere::Style(), spades::IntVector3(120, 150, 170), Distance);
		// looking this many blocks beside and below their eyes
		auto on = [&](Vector3 at, float beside, float below, float zoom = 1.f) {
			AimAssist assist;
			const Vector3 front = (at + MakeVector3(0, beside, below) - eye).Normalize();
			float amount = 0.f;
			for (int i = 0; i < 20; i++)
				amount = assist.Update(1.f / 60.f, world, *world.GetPlayer(0), front, zoom, *air, 1).slower;
			return amount / AimAssist::MostFor(1);
		};
		const Vector3 at = eye + MakeVector3(20, 0, 0);
		put(1, 1, at);
		Check(on(at, 0.f, 0.f) == 1.f && on(at, 0.f, 1.f) == 1.f && on(at, 0.3f, 2.f) == 1.f,
		      "aiming is slower on an enemy, from head to foot");
		Check(on(at, 1.f, 1.f) == 0.f && on(at, -1.f, 1.f) == 0.f && on(at, 0.f, -1.1f) == 0.f &&
		        on(at, 0.f, 3.2f) == 0.f,
		      "but not beside one");
		const Vector3 above = eye + MakeVector3(3, 0, 12);
		put(1, 1, above);
		Check(on(above, 0.f, 0.f) == 1.f && on(above, 0.f, 2.f) == 1.f && on(above, 2.f, 0.f) == 0.f,
		      "the same from high above");
		put(1, 1, at);
		put(0, 1, eye);
		Check(on(at, 0.f, 0.f) == 0.f, "nor on somebody of the same team");
		put(0, 0, eye);

		// a wall up to the neck, and then one that hides all of the enemy
		for (int y = 95; y < 106; y++)
			for (int z = 31; z < 40; z++)
				map->Set(110, y, z, true, 0xff808080, true);
		Check(on(at, 0.f, 0.f) == 1.f && on(at, 0.f, 1.5f) == 0.f,
		      "of somebody behind a low wall, only the head counts");
		for (int y = 95; y < 106; y++)
			for (int z = 25; z < 31; z++)
				map->Set(110, y, z, true, 0xff808080, true);
		const Vector3 across = eye + MakeVector3(12, 12, 0);
		put(1, 1, across);
		const float open = on(across, 0.f, 0.f);
		for (int z = 25; z < 40; z++)
			for (int i = 0; i < 4; i++)
				map->Set(109 + (i & 1), 109 + (i >> 1), z, true, 0xff808080, true);
		const float closed = on(across, 0.f, 0.f);
		put(1, 1, at);
		Check(on(at, 0.f, 0.f) == 0.f && on(at, 0.f, 1.f) == 0.f && open == 1.f && closed == 0.f,
		      "nobody is felt through a wall");

		std::printf("     in the fog:");
		float last = 1.f;
		bool less = true;
		for (int far = 20; far < 140; far += 20) {
			const Vector3 there = eye + MakeVector3(0, static_cast<float>(far), 0);
			put(1, 1, there);
			const float amount = on(there, 0.f, 0.f);
			std::printf(" %d blocks %.2f (%.2f seen)", far, amount, air->GetFog(static_cast<float>(far)).g);
			less = less && amount <= last;
			last = amount;
		}
		std::printf("\n");
		Check(less && last == 0.f, "nor in the fog");
	}

	/** What a player gets from the aim assist: the view turns over somebody and past them. */
	void CheckPassing() {
		using spades::Vector3;
		using spades::client::Player;
		using spades::client::World;
		auto map = spades::Handle<GameMap>::New();
		World world(std::make_shared<spades::client::GameProperties>(
		  spades::ProtocolVersion::v075));
		world.SetMap(map);
		const Vector3 eye = MakeVector3(100.5f, 100.5f, 30.5f);
		auto put = [&](int id, Vector3 at) {
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(
			                      world, id, RIFLE_WEAPON, id, at, spades::IntVector3(0, 0, 0))));
			world.GetPlayer(id)->SetPosition(at);
		};
		put(0, eye);
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		air->Set(Atmosphere::Style(), spades::IntVector3(120, 150, 170), Distance);
		Settings settings;
		constexpr float dt = 1.f / 60.f;
		/** Seconds for which the crosshair is on a body `far` away. */
		auto pass = [&](float far, float tilt, float zoom, int strength) {
			put(1, eye + MakeVector3(far, 0, -1.f));
			Controls controls(settings);
			AimAssist assist;
			PadState pad;
			pad.rx = tilt;
			const float half = atanf(.4f / far);
			float on = 0.f;
			// several times, because a quick turn has few pictures with somebody in the middle
			for (int start = 0; start < 8; start++) {
				float yaw = -.5f - .01f * start;
				for (int i = 0; i < 2000 && yaw < .5f; i++) {
					const AimAssist::Help help = assist.Update(dt, world, *world.GetPlayer(0),
					                                   MakeVector3(cosf(yaw), sinf(yaw), 0.f), zoom,
					                                   *air, strength);
					const float last = yaw;
					yaw += controls.Look(pad, zoom, help, dt).yaw;
					const float part = std::min(yaw, half) - std::max(last, -half);
					if (part > 0.f)
						on += part / (yaw - last) * dt;
				}
			}
			return on / 8.f;
		};
		bool more = true, bounded = true;
		for (float zoom : {1.f, 2.4f})
			for (float far : {10.f, 30.f, 60.f})
				for (float tilt : {.4f, .6f, .8f, 1.f}) {
					const float without = pass(far, tilt, zoom, 0);
					std::printf("     %s, %2.0f blocks, stick at %.1f: %.3f s on them, longer by",
					            zoom > 1.f ? "sights" : "hip", far, tilt, without);
					float last = 1.f;
					for (int strength = 1; strength < Settings::NumAssists; strength++) {
						const float times = pass(far, tilt, zoom, strength) / without;
						std::printf(" %.2f", times);
						more = more && times > last * 1.02f;
						bounded = bounded && times < 1.05f / (1.f - AimAssist::MostFor(strength));
						last = times;
					}
					std::printf("\n");
				}
		Check(more && bounded, "each strength keeps the crosshair on somebody for longer");

		// somebody walks to the right, and then away from below
		put(1, eye + MakeVector3(10, 0, -1.f));
		auto turn = [&](Vector3 velocity, float x, float y, int strength) {
			world.GetPlayer(1)->SetVelocity(velocity);
			AimAssist assist;
			Controls controls(settings);
			PadState pad;
			pad.rx = x;
			pad.ry = y;
			Controls::Turn turn{0.f, 0.f};
			for (int i = 0; i < 4; i++)
				turn = controls.Look(pad, 1.f,
				                     assist.Update(dt, world, *world.GetPlayer(0),
				                                   MakeVector3(1, 0, 0), 1.f, *air, strength),
				                     dt);
			return turn;
		};
		const Vector3 right = MakeVector3(0, 0.2f, 0), still = MakeVector3(0, 0, 0);
		const Controls::Turn none = turn(right, 0.f, 0.f, 3);
		Check(none.yaw == 0.f && none.pitch == 0.f, "but never turns the view by itself");
		Check(turn(right, .5f, 0.f, 3).yaw == turn(right, .5f, 0.f, 0).yaw,
		      "whoever keeps up with somebody is not held back");
		const float along = turn(right, .9f, 0.f, 3).yaw, free = turn(right, .9f, 0.f, 0).yaw;
		const float against = turn(right, -.9f, 0.f, 3).yaw;
		std::printf("     stick at 0.9: %.2f a second, along with them %.2f, against %.2f\n", free / dt,
		            along / dt, against / dt);
		Check(along > 0.f && along < free && against < 0.f && -against < along,
		      "but turning past them, or the other way, is slower");
		Check(turn(MakeVector3(0, 0, 0.2f), 0.f, .5f, 3).pitch == turn(still, 0.f, .5f, 0).pitch &&
		        turn(still, 0.f, .5f, 3).pitch < turn(still, 0.f, .5f, 0).pitch,
		      "the same up and down");
	}

	void CheckRooms() {
		// ground at 60, and in it a tunnel, 5 blocks wide and 4 high, and a hall
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++)
				for (int z = 0; z < 64; z++) {
					const bool tunnel = x >= 100 && x < 105 && y >= 50 && y < 300 && z >= 50 && z < 54;
					const bool hall = x >= 200 && x < 230 && y >= 200 && y < 230 && z >= 36 && z < 56;
					map->Set(x, y, z, z >= 30 && !tunnel && !hall, 0x808080 | (100U << 24), true);
				}
		LogAudio audio;
		audio.SetMap(map.GetPointerOrNull());
		const auto listen = [&](float x, float y, float z) {
			for (int i = 0; i < 400; i++)
				audio.SetListener(MakeVector3(x, y, z), MakeVector3(1, 0, 0));
			std::printf("     room of size %d, echo %.3f\n", audio.echo.size, audio.echo.amount);
			return audio.echo;
		};
		const Echo field = listen(300.f, 100.f, 27.7f);
		const Echo tunnel = listen(102.5f, 170.f, 51.7f);
		const Echo hall = listen(215.f, 215.f, 53.7f);
		Check(field.amount < 0.1f, "there is hardly an echo in the open");
		Check(tunnel.amount > 0.25f && tunnel.size <= 2, "a tunnel has a short, strong one");
		Check(hall.amount > 0.25f && hall.size > tunnel.size, "and a hall has a longer one");

		const auto blocked = [&](float x, float y, float z) {
			audio.log.clear();
			audio.Play(SoundId::RifleFire, MakeVector3(x, y, z), {20.f, 1.f});
			return audio.log.size() == 1 && audio.log[0].blocked;
		};
		Check(!blocked(225.f, 205.f, 55.5f), "nothing is between two places in a hall");
		Check(blocked(215.f, 215.f, 28.f), "but the ground is between it and what is above");
		Check(!blocked(215.f, 215.f, 53.7f), "a sound right at the ear is not behind a wall");
		audio.SetMap(nullptr);
		Check(audio.echo.amount == 0.f && !blocked(215.f, 215.f, 28.f),
		      "without a map there are no walls");
	}

	/** Compares the shadow of a box with following the sun's rays through the map. */
	void CheckShadow() {
		auto map = spades::Handle<GameMap>::New();
		const auto ground = [](int x, int y) { return 58 + (x * 7 + y * 5 + x * y) % 4; };
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++)
				for (int z = 0; z < 64; z++)
					map->Set(x, y, z, z >= ground(x, y), 0x808080 | (100U << 24), true);
		SurfaceMap surface(*map, spades::IntVector3(0, 0, 0));
		surface.SetSunlight(true);
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		air->Set(Atmosphere::Style(), spades::IntVector3(0, 0, 0), Distance);

		constexpr int SizeX = 6, SizeY = 4, SizeZ = 22;
		spades::Handle<spades::VoxelModel> voxels = spades::Handle<spades::VoxelModel>::New(SizeX, SizeY, SizeZ);
		for (int x = 0; x < SizeX; x++)
			for (int y = 0; y < SizeY; y++)
				for (int z = 0; z < SizeZ; z++)
					voxels->SetSolid(x, y, z, 0xffffff);
		voxels->SetOrigin(MakeVector3(SizeX * -.5f, SizeY * -.5f, 0.f));
		Model model(*voxels);
		model.FindParts(*voxels);

		int right = 0, wrong = 0, left = 0;
		for (int i = 0; i < 60; i++) {
			const spades::Vector3 eye = MakeVector3(200.f + i * 1.37f, 200.f + i * 2.71f, 55.f + i % 3 * 0.4f);
			const spades::Matrix4 matrix = spades::Matrix4::Translate(eye) *
			                               spades::Matrix4::Rotate(MakeVector3(0, 0, 1), i * 0.7f) *
			                               spades::Matrix4::Rotate(MakeVector3(1, 0, 0), i % 5 * 0.1f) *
			                               spades::Matrix4::Scale(0.1f);
			const Camera cam = Camera::Look(eye + MakeVector3(-9.f, -9.f, -9.f), MakeVector3(1, 1, 1),
			                                0.6f, 1.4286f);
			ModelRenderer renderer(cam, *air);
			Shadow shadow(surface, eye, 5.f);
			shadow.Add(model, matrix);
			shadow.Draw(renderer, cam, *air);
			const Solids solids = renderer.Get();
			left += solids.vertexCount;

			// back from where VU1 draws it to the map
			struct Piece {
				spades::Vector3 low, high;
			};
			std::vector<Piece> pieces;
			const spades::Vector3 back[3] = {cam.Turn(MakeVector3(1, 0, 0)), cam.Turn(MakeVector3(0, 1, 0)),
			                                 cam.Turn(MakeVector3(0, 0, 1))};
			const auto toMap = [&](spades::Vector3 v) {
				return MakeVector3(cam.x + spades::Vector3::Dot(back[0], v),
				                   cam.y + spades::Vector3::Dot(back[1], v),
				                   cam.z + spades::Vector3::Dot(back[2], v));
			};
			for (int b = 0; b < solids.batchCount; b++) {
				const ModelBatch &batch = solids.batches[b];
				const ModelPlace &place = solids.places[batch.place];
				for (int f = 0; f < batch.count; f++) {
					const auto corner = [&](const uint8_t (&c)[3]) {
						const int x = batch.axis == 1 ? c[1] : c[0], y = batch.axis == 1 ? c[0] : c[1];
						return toMap(place.origin + place.axes[0] * static_cast<float>(x) +
						             place.axes[1] * static_cast<float>(y) +
						             place.axes[2] * static_cast<float>(c[2]));
					};
					pieces.push_back({corner(batch.faces[f].first), corner(batch.faces[f].last)});
				}
			}

			const spades::Matrix4 toBox = matrix.Inversed();
			// Whether the sun's ray to a place meets the box, made larger by `more`.
			const auto hits = [&](spades::Vector3 p, float more) {
				for (float t = 0.f; t < 12.f; t += 0.02f) {
					const spades::Vector3 v = (toBox * MakeVector3(p.x, p.y - t, p.z - t)).GetXYZ();
					if (v.x > -.5f * SizeX - .5f - more && v.x < .5f * SizeX - .5f + more &&
					    v.y > -.5f * SizeY - .5f - more && v.y < .5f * SizeY - .5f + more &&
					    v.z > -.5f - more && v.z < SizeZ - .5f + more)
						return true;
				}
				return false;
			};
			const auto check = [&](spades::Vector3 p) {
				for (float t = 0.01f; t < 12.f; t += 0.05f)
					if (map->IsSolidWrapped(static_cast<int>(p.x), static_cast<int>(std::floor(p.y - t)),
					                        static_cast<int>(std::floor(p.z - t))))
						return; // no sun anyway
				const bool shown = std::any_of(pieces.begin(), pieces.end(), [&](const Piece &q) {
					constexpr float Hair = 0.01f;
					return p.x > q.low.x - Hair && p.x < q.high.x + Hair && p.y > q.low.y - Hair &&
					       p.y < q.high.y + Hair && p.z > q.low.z - Hair && p.z < q.high.z + Hair;
				});
				// The shadow has 12 pixels per block, and a voxel of the box is a tenth of one.
				if (hits(p, -1.f))
					(shown ? right : wrong)++;
				else if (!hits(p, 1.f))
					wrong += shown;
			};
			for (int x = static_cast<int>(eye.x) - 3; x <= static_cast<int>(eye.x) + 3; x++)
				for (int y = static_cast<int>(eye.y) - 2; y <= static_cast<int>(eye.y) + 8; y++)
					for (float a = 0.1f; a < 1.f; a += 0.2f)
						for (float b = 0.1f; b < 1.f; b += 0.2f) {
							const float top = static_cast<float>(ground(x, y));
							check(MakeVector3(x + a, y + b, top));
							for (float z = top; z < ground(x, y - 1); z += 1.f)
								check(MakeVector3(x + a, static_cast<float>(y), z + b));
						}
		}
		std::printf("     %d places in the shadow, %d wrong\n", right, wrong);
		Check(right > 1000 && wrong == 0 && left == 0, "a shadow is where the sun's rays are stopped");
	}

	/** With a long view, blocks far away are twice as wide. Nothing may be missing between them. */
	void CheckLongView(spades::Handle<GameMap> map, HostGfx &gfx, const std::string &name,
	                   const std::string &out) {
		View view(map);
		view.time = -1.f;
		srand(8);
		long seen[3] = {}, holes[3] = {}, bulky[3] = {}, faces[3] = {};
		int needless = 0;
		const auto any = [] { return rand() * (1.f / RAND_MAX); };
		for (int i = 0; i < 12; i++) {
			const float x = any() * 511.f, y = any() * 511.f, yaw = any() * 6.28f;
			const float up = i % 3 ? 2.25f : 12.f, pitch = any() * .3f - .05f;
			for (int k = 0; k < 3; k++) {
				view.distance = 128.f + k * 32.f;
				view.SetFog(170);
				view.world->SetAtmosphere(*view.air);
				view.Look(x, y, up, yaw, pitch, 250);
				needless += view.Look(x, y, up, yaw, pitch, 5);
				gfx.Clear();
				const long before = gfx.faces;
				gfx.Scene(view.world->GetScene(), Solids());
				faces[k] += gfx.faces - before;
				const Camera &cam = view.world->GetScene().cam;
				for (int v = 3; v < HostGfx::Height; v += 7)
					for (int u = 3; u < HostGfx::Width; u += 7) {
						const float right = ((u + .5f) / HostGfx::Width * 2.f - 1.f) * cam.tanX,
						            down = ((v + .5f) / HostGfx::Height * 2.f - 1.f) * cam.tanY;
						const float ahead = cam.cosPitch - down * cam.sinPitch;
						const spades::Vector3 way = MakeVector3(ahead * cam.cosYaw - right * cam.sinYaw,
						                                        ahead * cam.sinYaw + right * cam.cosYaw,
						                                        cam.sinPitch + down * cam.cosPitch);
						const spades::Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);
						const auto hit = map->CastRay2(eye, way.Normalize(), 400);
						if (!hit.hit || hit.startSolid)
							continue;
						const spades::Vector3 to = hit.hitPos - eye;
						const float along = std::hypot(to.x, to.y), depth = cam.ToView(hit.hitPos).z;
						if (along > view.distance - 2.f || depth < 1.f)
							continue;
						// what is there is as close as it should be, or closer
						const float shown = WorldDepth / std::max(gfx.DepthAt(u, v), 1.e-9f);
						seen[k]++;
						holes[k] += shown > depth * 1.01f + 1.5f;
						bulky[k] += shown < depth * .9f - 6.f;
					}
			}
			gfx.Save(out + "/long_" + name + std::to_string(i) + ".ppm");
		}
		std::printf("     %s: faces at 128, 160 and 192 blocks: %ld, %ld, %ld\n", name.c_str(),
		            faces[0] / 12, faces[1] / 12, faces[2] / 12);
		std::printf("     %ld places, %ld are holes, %ld are far too close (%ld, %ld, %ld at 128)\n",
		            seen[2], holes[2], bulky[2], seen[0], holes[0], bulky[0]);
		// some of these lines of sight go exactly along an edge
		Check(holes[2] <= holes[0] + 3 && seen[2] > 10000,
		      "there are no holes between blocks of two sizes");
		Check(bulky[2] * 200 < seen[2], "and they are about where they should be");
		Check(needless == 0, "nothing is made again and again there");
	}

	/** Waves, from places on and next to the water of a map. */
	void CheckWater(spades::Handle<GameMap> map, HostGfx &gfx, const std::string &out) {
		for (int y = 0; y < 512; y++)
			for (int x = 0; x < 512; x++)
				map->Set(x, y, 63, true, 0x64704020 + ((x / 32 + y / 32) & 1) * 0x101010, true);
		View view(std::move(map));
		const auto water = [&](int x, int y) { return SurfaceMap::Top(view.surface->At(x, y)) == 63; };
		// where most of what is around is water
		int bestX = 0, bestY = 0, most = -1;
		for (int y = 20; y < 492; y += 4)
			for (int x = 20; x < 492; x += 4) {
				int sum = 0;
				for (int j = -20; j <= 20; j += 2)
					for (int i = -20; i <= 20; i += 2)
						sum += water(x + i, y + j);
				if (sum > most && water(x, y)) {
					most = sum;
					bestX = x;
					bestY = y;
				}
			}
		std::printf("     water around %d, %d\n", bestX, bestY);
		gfx.samples = 4;
		static constexpr struct {
			const char *name;
			float up, yaw, pitch;
		} Views[] = {{"water_low", 1.75f, 0.6f, .1f}, {"water_high", 9.f, 2.f, .35f}, {"water_down", 2.25f, 4.f, .9f}, {"water_flat", 2.25f, 3.4f, 0.f}};
		for (const auto &v : Views) {
			view.time = 1234.5f;
			view.Look(bestX + .3f, bestY + .6f, v.up, v.yaw, v.pitch, 120);
			gfx.Clear();
			gfx.Scene(view.world->GetScene(), Solids());
			gfx.Save(out + "/" + v.name + ".ppm");
		}
		gfx.samples = 1;

		// The still water below gets the colour of the sky, to see whether there are holes.
		srand(5);
		const spades::IntVector3 sky = view.air->fogColor;
		for (Atmosphere::Seen &seen : view.air->water)
			seen = {};
		long covered = 0, holes = 0, corners = 0, far = 0;
		const auto any = [] { return rand() * (1.f / RAND_MAX); };
		for (int i = 0; i < 60; i++) {
			// some of them from as close to the water as one can get
			const float x = bestX + any() * 16.f - 8.f, y = bestY + any() * 16.f - 8.f;
			const float up = i % 3 ? 1.35f : 2.f + any() * 8.f, yaw = any() * 6.28f, pitch = any() * 1.8f - .3f;
			view.time = 100.f + i;
			view.Look(x, y, up, yaw, pitch, i ? 4 : 60);
			const BlockScene &scene = view.world->GetScene();
			gfx.Clear();
			gfx.Scene(scene, Solids());
			for (int v = 4; v < HostGfx::Height; v += 8)
				for (int u = 4; u < HostGfx::Width; u += 8) {
					// where does this look at the water?
					const Camera &cam = scene.cam;
					const float right = ((u + .5f) / HostGfx::Width * 2.f - 1.f) * cam.tanX,
					            down = ((v + .5f) / HostGfx::Height * 2.f - 1.f) * cam.tanY;
					const float fall = cam.cosPitch * down + cam.sinPitch,
					            ahead = cam.cosPitch - down * cam.sinPitch;
					if (fall <= 0.f)
						continue;
					const float t = (63.f - cam.z) / fall;
					if (t * t * (ahead * ahead + right * right) > 20.f * 20.f)
						continue;
					const bool hole = (gfx.At(u, v) & 0xffffff) == (RGBA(sky.x, sky.y, sky.z, 0) & 0xffffff);
					holes += hole;
					covered += !hole;
				}
			// what the GS gets in 720p
			alignas(16) static uint64_t words[32768];
			const WaterView large(*scene.water, scene.cam, *view.air, ViewW, 720.f, 2048.f, 32767.f);
			const uint64_t *const end = large.Draw(WaterView::Head(), words, words + 32768);
			for (const uint64_t *w = words; w < end;) {
				const int count = static_cast<int>(w[4]);
				w += 6;
				for (int k = 0; k < count; k++, w += 2, corners++) {
					const float atX = (w[1] & 0xffff) / 16.f - 2048.f - ViewW * .5f,
					            atY = ((w[1] >> 16) & 0xffff) / 16.f - 2048.f - 360.f;
					far += fabsf(atX) > GuardBand + 1.f || fabsf(atY) > GuardBand + 1.f || (w[1] >> 32) > 65535;
				}
			}
		}
		std::printf("     %ld places are water or land, %ld are holes, %ld corners\n", covered, holes, corners);
		Check(holes == 0 && covered > 50000, "the waves cover all of the water close to the eye");
		Check(far == 0 && corners > 20000, "the GS can draw them in 720p");
	}
} // namespace

void CheckWorld(const std::vector<unsigned char> &vxl, const Assets &assets, HostGfx &gfx,
                const std::string &out) {
	CheckPace();
	CheckSmoothing();
	CheckShadow();
	CheckRooms();
	CheckDots();
	CheckFragments();
	CheckCollapse();
	CheckRolling();
	CheckFlashes();
	CheckTurning();
	CheckAimAssist();
	CheckPassing();
	CheckFlashlights(gfx, assets, out);
	CheckFaces(gfx);

	spades::MemoryStream stream(reinterpret_cast<const char *>(vxl.data()), vxl.size());
	const std::size_t memory = check::freeMemory;
	for (int which = 0; which < 2; which++) {
		// so little memory that not everything around the eye fits
		check::freeMemory = which ? 3700 << 10 : 3000 << 10;
		View view(which ? MakeMaze() : spades::Handle<GameMap>(GameMap::Load(&stream), false));
		const char *const name = which ? "maze" : "map";
		CheckFindWall(*view.map);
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
			gfx.Scene(view.world->GetScene(), Solids());
		}
		gfx.Save(out + "/" + name + ".ppm");
		Check(gfx.missingFaces == before, "no large face is left out for being too close");
		Check(gfx.wrongPairs == 0, "VIF1 gets whole pairs of faces");
	}
	check::freeMemory = memory;
	CheckEdits(gfx, out);
	spades::MemoryStream once(reinterpret_cast<const char *>(vxl.data()), vxl.size());
	CheckLongView(spades::Handle<GameMap>(GameMap::Load(&once), false), gfx, "map", out);
	CheckLongView(MakeMaze(), gfx, "maze", out);
	spades::MemoryStream again(reinterpret_cast<const char *>(vxl.data()), vxl.size());
	CheckWater(spades::Handle<GameMap>(GameMap::Load(&again), false), gfx, out);
}
