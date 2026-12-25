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
#include <Core/VoxelModel.h>

#include "../src/pace.h"
#include "../src/shadow.h"
#include "../src/smoothing.h"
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

	/** Compares the shadow of a box with following the sun's rays through the map. */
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
} // namespace

void CheckWorld(const std::vector<unsigned char> &vxl, HostGfx &gfx, const std::string &out) {
	CheckPace();
	CheckSmoothing();
	CheckShadow();
	CheckRooms();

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
			gfx.Scene(view.world->GetScene(), Solids());
		}
		gfx.Save(out + "/" + name + ".ppm");
		Check(gfx.missingFaces == before, "no large face is left out for being too close");
		Check(gfx.wrongPairs == 0, "VIF1 gets whole pairs of faces");
	}
	check::freeMemory = memory;
	CheckEdits(gfx, out);
}
