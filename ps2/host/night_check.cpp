// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Checks of the night, when only lamps and flashes light the map.

#include <cmath>
#include <cstdio>
#include <memory>

#include <Client/GameMap.h>
#include <Client/GameProperties.h>
#include <Client/World.h>

#include "../src/bodies.h"
#include "../src/corpse.h"
#include "../src/flashes.h"
#include "../src/flashlights.h"
#include "../src/offline_game.h"
#include "../src/world_view.h"
#include "check.h"

using namespace ps2;
using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Player;
using spades::client::World;

namespace {
	int Brightness(uint32_t c) { return (c & 255) + (c >> 8 & 255) + (c >> 16 & 255); }

	/** How bright the brightest pixel of a part of the picture is, and all of them on average. */
	struct Light {
		int most = 0;
		float average = 0.f;
		Light(const HostGfx &gfx, int left, int top, int right, int bottom) {
			for (int y = top; y < bottom; y++)
				for (int x = left; x < right; x++) {
					const int bright = Brightness(gfx.At(x, y));
					most = std::max(most, bright);
					average += static_cast<float>(bright);
				}
			average /= static_cast<float>((right - left) * (bottom - top));
		}
	};

	/** On flat ground, a wall, and three others who stand in the dark. */
	void CheckLights(HostGfx &gfx, const Assets &assets, const std::string &out) {
		auto map = spades::Handle<GameMap>::New();
		for (int x = 0; x < 512; x++)
			for (int y = 0; y < 512; y++) {
				const int top = x == 120 ? 46 : 58;
				const bool screen = x == 104 && y >= 84 && y < 92;
				for (int z = 0; z < 64; z++)
					map->Set(x, y, z, z >= (screen ? 50 : top),
					         ((x ^ y) & 4 ? 0x507080 : 0x90a0a0) | (100U << 24), true);
			}
		World world(std::make_shared<spades::client::GameProperties>(spades::ProtocolVersion::v075));
		world.SetMap(map);
		world.GetTeam(0).color = IntVector3(60, 90, 220);
		const auto put = [&](int id, Vector3 at, Vector3 front) {
			world.SetPlayer(id, std::unique_ptr<Player>(new Player(world, id, RIFLE_WEAPON, 0, at,
			                                                       IntVector3(0, 0, 0))));
			world.GetPlayer(id)->SetPosition(at);
			world.GetPlayer(id)->SetOrientation(front.Normalize());
		};
		put(1, MakeVector3(104.f, 100.f, 55.7f), MakeVector3(-1, .3f, 0)); // in the middle
		put(2, MakeVector3(112.f, 93.f, 55.7f), MakeVector3(1, .5f, 0));   // to the left
		put(3, MakeVector3(114.f, 106.f, 55.7f), MakeVector3(-1, 0, 0));   // to the right

		SurfaceMap surface(*map, IntVector3(120, 150, 170));
		surface.SetLight(SurfaceMap::Light::Night);
		std::unique_ptr<Atmosphere> air(new Atmosphere());
		Atmosphere::Style style;
		style.night = true;
		air->Set(style, IntVector3(0, 0, 0), 128.f);
		air->SetWater(style, 128.f, 10.f);
		WorldView view(*map, surface);
		view.SetAtmosphere(*air);
		const Camera cam = Camera::Look(MakeVector3(92.f, 99.f, 53.f),
		                                MakeVector3(1.f, 0.05f, 0.1f).Normalize(), 0.55f, 1.4286f);
		for (int i = 0; i < 200; i++)
			view.Prepare(cam, 128.f, 0.f);
		Bodies bodies(assets);
		Corpses corpses;
		Flashlights lights;
		Flashes flashes;
		surface.SetLamps(&flashes, &lights);

		const auto shot = [&](const Gfx::Spot *spot, const char *name) {
			gfx.Clear();
			ModelRenderer renderer(cam, *air, gfx.CanHideLight());
			bodies.Draw(renderer, cam, world, corpses, surface, *air, -1, 128.f);
			gfx.Scene(view.GetScene(), renderer.Get());
			renderer.KeepLit();
			std::vector<SolidVertex> lit;
			flashes.AddTriangles(lit, *map, surface, cam, *air, gfx.CanHideLight());
			lights.AddTriangles(lit, cam, world, *air, -1, gfx.CanHideLight());
			gfx.Darken(view.GetScene(), spot, lit.data(), static_cast<int>(lit.size()), renderer.Get());
			renderer.Clear();
			if (name)
				gfx.Save(out + "/" + name + ".ppm");
		};
		const auto all = [&] { return Light(gfx, 0, 0, HostGfx::Width, HostGfx::Height); };
		shot(nullptr, nullptr);
		Check(all().most == 0, "at night, nobody can see anything");

		const Gfx::Spot spot = {ViewW * .5f, ViewH * .5f, ViewW * .5f / cam.tanX, ViewH * .5f / cam.tanY,
		                        1.5f, Gfx::SpotlightColor()};
		shot(&spot, "night_flashlight");
		const Light middle(gfx, 300, 200, 340, 240), corner(gfx, 0, 0, 40, 40);
		std::printf("     own flashlight: %.0f in the middle, %.0f in the corner\n", middle.average,
		            corner.average);
		Check(middle.average > 120.f && corner.average < 30.f, "without a flashlight of one's own");

		flashes.Add(MakeVector3(110.f, 98.f, 56.f), 10.f, 2.f, .4f);
		shot(nullptr, "night_explosion");
		const Light close(gfx, 300, 200, 340, 300);
		flashes.Update(.3f);
		shot(nullptr, nullptr);
		const Light later(gfx, 300, 200, 340, 300);
		flashes.Update(.2f);
		shot(nullptr, nullptr);
		std::printf("     explosion: %.0f, then %.0f, then %d\n", close.average, later.average, all().most);
		Check(close.average > 60.f && later.average < close.average * .8f && later.average > 0.f &&
		        all().most == 0,
		      "an explosion lights up all around it for a moment");

		{
			// with the eyes of the one in the middle, who looks down
			const Vector3 eye = world.GetPlayer(1)->GetEye();
			const Vector3 front = world.GetPlayer(1)->GetFront2D() * .1f + MakeVector3(0, 0, 1);
			const Camera own = Camera::Look(eye, front.Normalize(), 0.55f, 1.4286f);
			const auto legs = [&](const char *name) {
				view.Prepare(own, 128.f, 0.f);
				gfx.Clear();
				ModelRenderer renderer(own, *air, gfx.CanHideLight());
				bodies.Draw(renderer, own, world, corpses, surface, *air, 1, 128.f);
				gfx.Scene(view.GetScene(), renderer.Get());
				renderer.KeepLit();
				gfx.Darken(view.GetScene(), nullptr, nullptr, 0, renderer.Get());
				renderer.Clear();
				if (name)
					gfx.Save(out + "/" + name + ".ppm");
				return Light(gfx, 0, 0, HostGfx::Width, HostGfx::Height).average;
			};
			const float dark = legs(nullptr);
			flashes.Add(eye + MakeVector3(-4.f, 3.f, 1.f), 10.f, 2.f, .4f);
			const float lit = legs("night_own_explosion");
			flashes.Clear();
			std::printf("     one's own body: %.1f in the dark, %.1f next to an explosion\n", dark, lit);
			Check(dark == 0.f && lit > 2.f, "an explosion shows one's own body");
			view.Prepare(cam, 128.f, 0.f);
		}

		lights.Switch(2, true);
		lights.Switch(3, true);
		for (int i = 0; i < 60; i++)
			lights.Update(1.f / 60.f);
		shot(nullptr, nullptr);
		shot(nullptr, "night_others");
		const Light wall = all();
		// who stands in the beam of somebody
		const Vector3 lit = surface.LampsAt(MakeVector3(104.f, 106.f, 55.4f)),
		              behind = surface.LampsAt(MakeVector3(116.f, 106.f, 55.4f)),
		              hidden = surface.LampsAt(MakeVector3(114.f, 88.f, 55.4f));
		std::printf("     others' flashlights: up to %d; in the beam %.2f, behind it %.2f, beside it %.2f\n",
		            wall.most, lit.x, behind.x, hidden.x);
		Check(wall.most > 150 && wall.average < 60.f && lit.x > .5f && behind.x == 0.f && hidden.x == 0.f,
		      "and one sees what others shine on");
	}

	void CheckGame(const std::vector<unsigned char> &vxl, HostGfx &gfx, const Assets &assets,
	               const std::string &out) {
		LogAudio audio;
		Settings settings;
		settings.offlineNight = true;
		OfflineGame game(vxl.data(), vxl.size(), settings, assets, audio);
		const auto run = [&](uint32_t buttons, float seconds) {
			PadState pad;
			pad.buttons = buttons;
			for (int i = 0; i < static_cast<int>(seconds * 60.f + .5f); i++)
				game.Update(1.f / 60.f, pad);
		};
		const auto save = [&](const char *name) {
			gfx.Clear();
			game.Render(gfx);
			if (name)
				gfx.Save(out + "/" + name + ".ppm");
		};
		run(0, 2.f);
		save("night_dark");
		// between the text at the top and what the player has in hand
		const Light dark(gfx, 150, 160, 300, 300);
		Check(dark.most == 0, "offline, it can be night, too");
		run(ButtonRight, .05f);
		run(0, 1.f);
		save("night_own");
		const Light light(gfx, 200, 160, 320, 300);
		std::printf("     with the flashlight: %.0f\n", light.average);
		Check(light.average > 60.f, "and there is a flashlight");
		run(ButtonR2, .05f);
		save("night_shot");
		// what one sees of oneself, in front of green ground
		PadState down;
		down.ry = 1.f;
		for (int i = 0; i < 90; i++)
			game.Update(1.f / 60.f, down);
		run(0, 1.f);
		save("night_down");
		const Light legs(gfx, 170, 340, 230, 400);
		run(ButtonRight, .05f);
		run(0, .5f);
		save("night_down_dark");
		const Light noLegs(gfx, 170, 340, 230, 400);
		std::printf("     looking down: %.0f, without the flashlight %.0f\n", legs.average, noLegs.average);
		Check(legs.average > 20.f && noLegs.most == 0, "one sees one's own legs in the light");
		run(ButtonR2, .03f);
		save("night_down_shot");
		Check(Light(gfx, 170, 340, 230, 400).average > 5.f, "and in the light of a shot");
		run(0, .5f);
		run(ButtonRight, .05f);
		down.ry = -1.f;
		for (int i = 0; i < 45; i++)
			game.Update(1.f / 60.f, down);
		run(0, 2.f);
		run(ButtonRight, .05f);
		run(0, .5f);
		run(ButtonR2, .03f);
		save("night_shot_dark");
		Check(Light(gfx, 150, 160, 300, 300).most > 0, "a shot shows a little for a moment");
		settings.offlineNight = false;
		run(0, .5f);
		save("night_over");
		Check(Light(gfx, 0, 160, 320, 300).average > 150.f, "until the sun comes back");

		// where the shot goes on the small map, for a moment
		std::vector<uint32_t> small[3];
		run(ButtonR2, .03f);
		for (int i = 0; i < 3; i++) {
			save(i ? nullptr : "map_shot");
			for (int y = 24; y < 148; y++)
				for (int x = 486; x < 610; x++)
					small[i].push_back(gfx.At(x, y));
			run(0, 1.f);
		}
		int during = 0, after = 0;
		for (std::size_t i = 0; i < small[0].size(); i++) {
			during += small[0][i] != small[1][i];
			after += small[1][i] != small[2][i];
		}
		std::printf("     a shot changes %d pixels of the small map, and %d change later\n", during,
		            after);
		Check(during > 20 && after < during / 4, "the small map shows a shot");
		// lines may not leave the window, wherever they go
		MapTracers tracers;
		for (int i = 0; i < 60; i++) {
			const float a = i * .1f;
			tracers.Add(MakeVector3(200.f, 200.f, 40.f),
			            MakeVector3(200.f + cosf(a) * 120.f, 200.f + sinf(a) * 120.f, 40.f), 1000.f);
		}
		gfx.Clear();
		tracers.Draw(gfx, 170.f, 180.f, 300.f, 200.f, 1.f, 1.f, 60.f, 50.f);
		gfx.Save(out + "/map_lines.ppm");
		int inside = 0, outside = 0;
		for (int y = 0; y < HostGfx::Height; y++)
			for (int x = 0; x < HostGfx::Width; x++)
				if (Brightness(gfx.At(x, y)))
					(x >= 300 && x < 360 && y >= 200 && y < 250 ? inside : outside)++;
		std::printf("     lines: %d pixels inside, %d outside\n", inside, outside);
		Check(inside > 1000 && outside == 0, "and never next to it");
	}
} // namespace

void CheckNight(const std::vector<unsigned char> &vxl, HostGfx &gfx, const Assets &assets,
                const std::string &out) {
	CheckLights(gfx, assets, out);
	CheckGame(vxl, gfx, assets, out);
}
