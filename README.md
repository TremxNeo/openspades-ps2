# OpenSpades for PlayStation 2

An unofficial port of OpenSpades, the open-source client for Ace of Spades 0.75 and
0.76, to the PlayStation 2. It is one homebrew ELF: join servers with a network cable, or
walk around, dig, build and shoot offline.

| Main menu | 16 against 16, online |
| --- | --- |
| ![The main menu](ps2/screenshots/menu.jpg) | ![A match with 32 players](ps2/screenshots/match.jpg) |
| **At night, on a server with Teamplay** | **Offline** |
| ![Players at night](ps2/screenshots/night.jpg) | ![A lake with waves](ps2/screenshots/waves.jpg) |

These pictures were taken in an emulator, and the other 31 players in that match are bots.

## Sources

- **[OpenSpades](https://github.com/yvt/openspades)** by yvt and its contributors is what
  this is a port of. The world and its rules, movement, weapons, map and model loading, and
  the connection to a server are its own code in `Sources/`, nearly as it is. The history of
  this repository goes on from its commit
  [ff9b3e7](https://github.com/yvt/openspades/commit/ff9b3e71b9ad26dda940923515de8b46f4bba5a5).
  The models, sounds and fonts are OpenSpades' as well. How the game looks, sounds and moves
  follows its desktop version.
- **[ZeroSpades](https://github.com/siecvi/zerospades)** by siecvi and its contributors
  is the active desktop version, and the reference for what servers expect today. The pie
  menu and Teamplay are its code, adapted. The newer protocol extensions, many bug fixes,
  the weapon and player animations, falling bodies, the item and health bars with their
  pictures, and the numbers for hits follow it.
- Drawing, sound, input, the network adapter, menus and everything else in [`ps2/`](ps2)
  was written for the console.

[ps2/README.md](ps2/README.md#what-is-openspades-and-what-is-new) says it file by file.

This port is not made or supported by the authors of OpenSpades or ZeroSpades. Please
report its bugs here, not to them. It has nothing to do with Sony either.

## Run it

Get `openspades.elf` from the [releases](../../releases), or build it.

- On a console: copy `openspades.elf` to a FAT32 USB stick, and start it with a homebrew
  launcher such as wLaunchELF. The map, models and sounds are inside, so it needs no other
  files.
- In an emulator based on PCSX2, start the ELF directly.

It starts in 480p, which needs a component cable. Hold Triangle while it starts for
interlaced output.

[The manual](ps2/README.md) has the rest: playing online, the network settings of
emulators, all controls and settings, and how the aim assist works.

## State

The current one is build 14 of 26 December 2026. [All builds](ps2/BUILDS.md) lists what each
one brought, and what was wrong with it.

[How the game works](ps2/BREAKDOWN.md) goes through its parts, says which chip does what, and
how much of the console build 14 uses. By estimates from an emulator, that is a quarter of the
main processor offline, and half of it among 28 players at night.

- Builds up to 4 ran on a real PlayStation 2. Everything since then has only
  been tested in emulators, so reports from consoles are welcome.
- The aim assist is on unless you change it, online as well. It only slows the stick down
  while the crosshair passes over an enemy that you can see. A server may have a rule
  against it.
- Offline there is one map and no opponents. Maps cannot be loaded from USB yet.

## Build

With [ps2dev](https://github.com/ps2dev/ps2dev), Python 3 with numpy and Pillow, and ffmpeg:

    (cd Resources && ./downloadpak.sh)   # OpenSpades' own models, sounds and fonts
    make -C ps2                          # ps2/build/openspades.elf

[More about that](ps2/README.md#build), and about the checks that run on a PC.

The desktop version's files are still here, as they were except for the changes in
`Sources/`. The desktop version itself is not maintained here: use OpenSpades or ZeroSpades.
Its own README is [README-OpenSpades.md](README-OpenSpades.md).

## Licence

The code is under the GNU General Public License, version 3 or later, like OpenSpades and
ZeroSpades: see [LICENSE](LICENSE), and [AUTHORS](AUTHORS) for the people behind OpenSpades.

The ELF also contains OpenSpades' models, sounds and fonts, which are **not** under the GPL.
Keep [ASSETS-LICENSE.md](ps2/ASSETS-LICENSE.md) with every copy of it. They may be shared
only as part of a free, non-commercial, open-source project like this one, and never the
sound files on their own.

[THIRD-PARTY.md](ps2/THIRD-PARTY.md) lists the libraries in the ELF and their licences.
