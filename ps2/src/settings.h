// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <cstddef>
#include <string>

#include <Client/PhysicsConstants.h>

namespace ps2 {
	/** What the player can change in the menu and on the map screen. */
	struct Settings {
		enum { MaxSpeed = 10 };
		/** 1 to `MaxSpeed`. */
		int lookSpeed = 5, aimSpeed = 5;
		enum { NumAssists = 4 };
		/** Index into `AssistNames`: how much slower the view turns on an enemy. */
		int assist = 2;
		static constexpr const char *AssistNames[NumAssists] = {"Off", "Light", "Medium", "Strong"};
		bool invertLook = false;
		bool holdToCrouch = false;

		enum { NumGuns = 3 };
		/** Rifle, SMG or shotgun. As in the desktop version, for the next life. */
		int nextGun = 0;
		/** The one of this life; not for the player to change. */
		int gun = 0;
		static constexpr const char *GunNames[NumGuns] = {"Rifle", "SMG", "Shotgun"};
		static constexpr WeaponType Guns[NumGuns] = {RIFLE_WEAPON, SMG_WEAPON, SHOTGUN_WEAPON};
		void ChooseGun(int step) { nextGun = (nextGun + step + NumGuns) % NumGuns; }

		enum { NumVideoModes = 3 };
		enum class Video { Interlaced480, Progressive480, Progressive720 };
		Video video = Video::Progressive480;
		/** Whether the TV stretches 480 lines to 16:9. 720p always is 16:9. */
		bool wideScreen = false;
		bool IsWide() const { return wideScreen || video == Video::Progressive720; }

		enum { NumSmoothings = 4, NumDistances = 5, NumOnlineDistances = 3, NumFields = 5 };
		/** Index into `SmoothingNames`; the first one follows the speed. */
		int smoothing = 0;
		/** Index into `Distances`: online, where nobody sees further than the others, and offline. */
		int distance = NumOnlineDistances - 1, offlineDistance = NumDistances - 1;
		/** Index into `Fields`. */
		int field = 1;
		/** Things from the desktop version. Without them it is like its software renderer. */
		bool sunlight = true, naturalFog = true, waves = true;
		bool clouds = true, grass = true;
		/** Drawn by the GS on its own, after the rest. */
		bool glow = true, lensFlare = true, motionBlur = false;
		/** Offline, only flashlights and flashes light the map, as servers can have it. */
		bool offlineNight = false;
		bool showSpeed = true;
		/** Whether sounds depend on the walls: echoes, and dull sounds from behind them. */
		bool echo = true;
		/** Online, how much one's hits have hurt others. */
		bool damageNumbers = true;
		/** The compass, and where one's team is, on servers that allow it. */
		bool teamMarkers = true;
		/** Above others of one's team: their names, only the arrows of such servers, or nothing. */
		enum NameTags { NamesOn, ArrowsOnly, NamesOff, NumNameTags };
		static constexpr const char *NameTagNames[NumNameTags] = {"On", "Arrows only", "Off"};
		int nameTags = NamesOn;

		enum class SmallMap { Near, Far, Off };
		SmallMap smallMap = SmallMap::Near;
		void ChangeSmallMap(int step) {
			smallMap = static_cast<SmallMap>((static_cast<int>(smallMap) + step + 3) % 3);
		}

		/** One of `NumLanguages`. */
		int language = 0;

		/** What others see online, with up to `MaxName` characters. */
		enum { MaxName = 15 };
		std::string name = "PS2Player";
		/** Whether to tell the others where this player joined from. */
		bool joinMessage = true;
		static constexpr const char *JoinMessage = "Joined from a PS2";
		/** Whether to use the console's network settings, if it has any. */
		bool cardNetwork = true;
		/** The last server that was typed in. */
		std::string address;

		static constexpr const char *SmoothingNames[NumSmoothings] = {"Automatic", "Off", "2x",
		                                                              "4x"};
		/** How often each picture is drawn, a fraction of a pixel apart, and averaged. */
		static constexpr int Samples[NumSmoothings] = {0, 1, 2, 4};
		/** How many blocks away the fog hides everything. */
		static constexpr int Distances[NumDistances] = {64, 96, 128, 160, 192};
		/** Vertical field of view in degrees. 68 is the desktop game's `cg_fov`. */
		static constexpr int Fields[NumFields] = {60, 68, 75, 82, 90};
	};

	/** All that is worth keeping, as lines of text. */
	std::string WriteSettings(const Settings &settings);
	/** Leaves alone what the text does not know or has wrong. */
	void ReadSettings(const char *text, std::size_t size, Settings &settings);
} // namespace ps2
