# OpenSpades for PlayStation 2

**Ace of Spades on a PlayStation 2, on the same servers as the PC players.** This is an
unofficial port of [OpenSpades](https://github.com/yvt/openspades), the open-source client for
Ace of Spades 0.75 and 0.76, made with [Claude](https://claude.ai). It is free, and one
homebrew ELF for consoles and emulators.

### [⬇ Download the latest build](../../releases/latest)

**Build 14.2 runs at around 50 to 60 FPS on a real PlayStation 2.** If you have one, please
try it and [tell us how it runs](../../issues).

[Manual](ps2/README.md) · [How it works, and what it takes from the console](ps2/BREAKDOWN.md) · [All builds](ps2/BUILDS.md)

![A match with 32 players, online](ps2/screenshots/gameplay.gif)

*Filmed in an emulator with build 13, in slowed time, and shown at normal speed. All other
players are bots. [A minute of it with sound](ps2/screenshots/gameplay.mp4?raw=true) is a
download of 4.6 MB.*

## What is in it

- **Online play** over the network adapter: a list of servers, chat, and matches with 32
  players and more. On servers that have them, also a compass, pings and night.
- **Buildings collapse** into bricks and dust when their ground is gone. Bodies fall, shells
  drop, water has waves that go up and down, and grass moves in the wind.
- **Light**: shadows from the sun, explosions and shots that light up what is around them, and
  nights with the flashlights of all players.
- **Sound** that echoes in tunnels and rooms, and is dull when it comes from behind a wall.
- **Written for the hardware**: both vector units and the graphics chip share the drawing. The
  aim is 60 FPS in 480p. 480i and 720p are in the settings.
- **Made for the controller**: a wheel of quick messages, a keyboard on the screen, and an
  aim assist that only slows the stick down and can be switched off.
- **Offline** there is one map to walk around, dig, build and try every weapon.
- English, Spanish and Brazilian Portuguese. Settings are kept on the memory card.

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

## Pictures

| Main menu | 16 against 16, online |
| --- | --- |
| ![The main menu](ps2/screenshots/menu.jpg) | ![A match with 32 players](ps2/screenshots/match.jpg) |
| **At night, on a server with Teamplay** | **Offline** |
| ![Players at night](ps2/screenshots/night.jpg) | ![A lake with waves](ps2/screenshots/waves.jpg) |

These were taken in an emulator, too, and the other 31 players in that match are bots.

## How it was made

It was made with Claude, the AI by [Anthropic](https://www.anthropic.com).
[TremxNeo](https://github.com/TremxNeo) had the idea, decided what goes into it and tested the
builds, and Claude wrote the code, the checks and these pages. The commits are signed like
that. The player in the clip is Claude as well.

The first build could walk, dig, build and fire a rifle, without sound, at 15 to 30 FPS on a
real PlayStation 2. The fourth ran at more than 50 on the same console, with sound and all
weapons. Online play came after that, when no console was at hand. So builds 5 to 14.1 were
only tested in emulators, mostly on an Android phone, also on public servers with people on
PCs. Build 14.2 is the first one since then that ran on a real console, at around 50 to 60 FPS.

## Run it

Get `openspades.elf` from the [latest release](../../releases/latest), or build it.

- On a console: copy `openspades.elf` to a FAT32 USB stick, and start it with a homebrew
  launcher such as wLaunchELF. The map, models and sounds are inside, so it needs no other
  files.
- In an emulator based on PCSX2, start the ELF directly.

It starts in 480p, which needs a component cable. Hold Triangle while it starts for
interlaced output.

[The manual](ps2/README.md) has the rest: playing online, the network settings of
emulators, all controls and settings, and how the aim assist works.

## State

The current one is build 14.2 of 27 December 2026. [All builds](ps2/BUILDS.md) lists what each
one brought, and what was wrong with it.

[How the game works](ps2/BREAKDOWN.md) goes through its parts, says which chip does what, and
how much of the console build 14 uses. By estimates from an emulator, that is a quarter of the
main processor offline, and half of it among 28 players at night.

- On a real PlayStation 2, build 14.2 ran at around 50 to 60 FPS. That is one report, without
  the map, the number of players, the resolution, or whether it was online.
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
