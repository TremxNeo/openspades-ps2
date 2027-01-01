// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <map>
#include <vector>

#include <Client/GameMap.h>
#include <Client/World.h>
#include <Core/Math.h>

#include "atmosphere.h"
#include "bodies.h"
#include "camera.h"
#include "gfx.h"
#include "net_events.h"

namespace ps2 {
	/**
	 * The flashlights of other players, which a server tells everybody about: after
	 * `Flashlight.cpp`, `FlashlightBudget.cpp` and `FlashlightGlare.cpp` of ZeroSpades.
	 */
	/**
	 * What `GameMap::CastRay2` finds on the way from `from` to `from + way`, in less than half
	 * the time: for light, not for the rules. `hitPos` is set only if something is hit.
	 */
	spades::client::GameMap::RayCastResult FindWall(const spades::client::GameMap &map,
	                                                spades::Vector3 from, spades::Vector3 way);

	class Flashlights {
	public:
		using Beam = spades::client::FlashlightBeam;
		/** `SetBeam` with this number is for all players that have no beam of their own. */
		enum { Everybody = 255 };
		/** Only the nearest ones shine on the map. The lamps of all can be seen. */
		enum { MostBeams = 12 };

		/** Switches all of them off. */
		void Clear() {
			lights.clear();
			places.clear();
			SwitchOffOwn();
		}
		void Switch(int player, bool on);
		void SetBeam(int player, const Beam &beam) { beams[player] = beam; }
		const Beam &GetBeam(int player) const;
		/** The player has left. */
		void Forget(int player);
		std::size_t CountLit() const { return lights.size(); }

		void Update(float dt);
		/** True while a flashlight that flickers is off. */
		bool IsDark(int player) const;

		/**
		 * What `Gfx::Shine` needs for them. `canHideLight` is what that says.
		 * @param hidden is the player whose eyes these are, or -1. That light is left out.
		 */
		void AddTriangles(std::vector<SolidVertex> &triangles, const Camera &cam,
		                  spades::client::World &world, const Atmosphere &atmosphere, int hidden,
		                  bool canHideLight);
		/** What can stand in front of a lamp. */
		struct Standing {
			spades::client::World &world;
			const Bodies &bodies;
			const Corpses &corpses;
			/** The player whose eyes these are, or -1: what they hold hides nothing. */
			int viewer;
		};
		/** The lamps themselves, for the same players as the last time. */
		void DrawLamps(Gfx &gfx, const Camera &cam, const Standing &standing,
		               const Atmosphere &atmosphere);

		/**
		 * For the night: the light of these at a place, where the sun would be 1, for each colour.
		 * They are where they were in the last `AddTriangles`.
		 */
		spades::Vector3 LightAt(const spades::client::GameMap &map, spades::Vector3 position) const;
		/**
		 * Where one's own is, which is not one of these, and how strong it is: 0 if it is off, and
		 * 1 usually.
		 */
		void SetOwn(const Beam &beam, spades::Vector3 lamp, spades::Vector3 front, float strength) {
			own = {beam, lamp, front, strength};
		}
		void SwitchOffOwn() { own.strength = 0.f; }
		/** The same as `LightAt` for that. Nobody asks about what is behind a wall. */
		spades::Vector3 OwnLightAt(spades::Vector3 position) const {
			return own.strength > 0.f ? LightAt(own.beam, own.lamp, own.front, position) * own.strength
			                          : spades::MakeVector3(0.f, 0.f, 0.f);
		}
		/** What is as close to that lamp as one's own hands gets little of the beam. */
		spades::Vector3 CloseLight() const {
			return spades::MakeVector3(.5f, .42f, .35f) * own.strength;
		}
		/** The same for one of them, and whether or not there is something in its way. */
		static spades::Vector3 LightAt(const Beam &beam, spades::Vector3 lamp, spades::Vector3 front,
		                               spades::Vector3 position);

	private:
		/** The middle of the beam, and rings around it. */
		enum { NumRings = 3, NumRays = 12, NumPoints = 1 + NumRings * NumRays };
		struct Light {
			int player;
			/** Seconds since it was switched on. */
			float age;
			/** Seconds until it goes out, or on again. */
			float flickerLeft;
			bool dark;
			/** How much one can see of the lamp, 0 to 1. */
			float shown;
			bool measured;
			/** Where the beam falls on the map, and how bright it is there. */
			spades::Vector3 points[NumPoints];
			/** The direction in which the block looks there. */
			spades::IntVector3 sides[NumPoints];
			float bright[NumPoints];
			int brightest;
		};
		std::vector<Light> lights;
		std::map<int, Beam> beams;
		struct {
			Beam beam;
			spades::Vector3 lamp, front;
			float strength;
		} own = {};
		/** The light that was the last to be measured. */
		int lastMeasured = -1;
		float sinceDrawn = 0.f;
		/** A light that is on, and its lamp. The nearest come first. */
		struct Place {
			int light, player;
			float distance;
			spades::Vector3 lamp, front;
		};
		static std::vector<Place> places;

		static void Measure(Light &light, const Beam &beam, const spades::client::GameMap &map,
		                    spades::Vector3 lamp, spades::Vector3 front);
		static void AddTriangles(std::vector<SolidVertex> &triangles, const Light &light,
		                         const Beam &beam, const Camera &cam, const Atmosphere &atmosphere,
		                         float strength);
		static void DrawLamp(Gfx &gfx, const Camera &cam, Light &light, const Beam &beam,
		                     const Standing &standing, const Atmosphere &atmosphere,
		                     spades::Vector3 lamp, spades::Vector3 front, float dt);
	};
} // namespace ps2
