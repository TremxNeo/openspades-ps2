# How the game works, and what it takes from the console

This is about build 14. The builds 14.1 to 14.3 change only little. [README.md](README.md) is the manual
and says what is in which file. [BUILDS.md](BUILDS.md) lists all builds.

1. [Resource use](#resource-use)
2. [Results on real devices](#results-on-real-devices)
3. [Which chip does what](#which-chip-does-what)
4. [One picture from start to end](#one-picture-from-start-to-end)
5. [The parts of the game](#the-parts-of-the-game)
6. [What comes from OpenSpades and ZeroSpades](#what-comes-from-openspades-and-zerospades)
7. [What limits it](#what-limits-it)

## Resource use

**All figures in this section are estimates from an emulator, not times from a real
PlayStation 2.** [How they were made](#how-the-figures-were-made) is below.

![Resource use of build 14](screenshots/resource-use.svg)

At 60 FPS, one picture may take 16.7 ms.

| Main processor | Per picture | Share |
| --- | ---: | ---: |
| Offline, walking by day, 192 blocks of view | 4.3 ms | 25% |
| Offline, walking at night with the flashlight | 4.4 ms | 26% |
| Online, walking through a dense map of buildings | 2.6 ms | 15% |
| Online, among 28 moving players by day | 6.5 ms | 39% |
| Online, among 28 players at night, all with flashlights | 8.5 ms | 51% |

The offline map takes more than the dense one because offline one sees 192 blocks far, not
128, and because of its grass and water. In the dense map, walls hide most of what is behind
them, so it is left out early.

Where the main processor's time goes, in ms per picture:

| | Offline, by day | 28 players, by day | 28 players, at night |
| --- | ---: | ---: | ---: |
| Finding out what is in view, and handing over the map | 2.0 | 1.6 | 1.4 |
| Players, what they hold, and their shadows | 0.8 | 2.0 | 1.5 |
| Grass and waves | 0.7 | 0.6 | 0.1 |
| Flashlights and the light of shots | 0 | below 0.1 | 1.9 |
| Rules and movement | 0.1 | 0.5 | 0.9 |
| Network | 0 | 0.4 | 0.6 |
| Display, maps and text | 0.1 | 0.2 | 0.2 |
| Pieces, sparks and smoke | below 0.1 | 0.1 | 0.1 |
| Everything else | 0.6 | 1.2 | 1.9 |

| Other processors | Offline | Dense map |
| --- | ---: | ---: |
| VU1, each point drawn once | 12% | 15% |
| VU1, smooth edges 4x | 49% | 58% |
| Graphics chip, each point drawn once | 3% | 6% |
| Graphics chip, smooth edges 4x | 13% | 24% |
| VU0, as a part of the main processor's time | 1.4% | 0.1% |

VU1 and the graphics chip are averages of 60 random places. The busiest of them took 25% of
VU1's time for one round, so there is no room for 4x in it, and the game picks fewer. Among 28
players, VU0 calculates for 1.8% of the time.

| Memory | Used | Share |
| --- | ---: | ---: |
| Main memory, 32 MB, offline | 21.1 MB | 66% |
| Main memory, 32 MB, in the dense map | 23.9 MB | 75% |
| Video memory, 4 MB, 480p | 3.9 MB | 98% |
| Video memory, 4 MB, 720p | 4 MB | 100% |
| Sound memory, 2 MB, with the largest echo | 1.6 MB | 82% |

The ELF has 5.6 MB. 1.8 MB of that are models, pictures and sounds, and 2.1 MB the map.

### Over time

The same walk offline, and a crowd of 28 test players by day. No two crowds are the same, so a
few points up or down mean nothing there.

| Build | Offline | 28 players | Why it changed |
| --- | ---: | ---: | --- |
| 4 | 95% | not possible yet | The main processor worked out the picture itself, with as much detail as it had time for |
| 9 | 19% | 68% | VU1 draws the map since build 5, with far fewer faces since 9 |
| 10.2 | 17% | 45% | VU1 draws the players, and hidden parts of the map are left out |
| 11 | 19% | 59% | Aim assist, own body, falling bodies, bricks, sparks, clouds, quick messages |
| 12 | 27% | 42% | Whole-program optimisation and VU0 since 11.2. Offline, 192 blocks of view, grass and waves |
| 14 | 25% | 39% | |

### How the figures were made

- **Main processor**: the emulator [Play!](https://github.com/jpd002/Play-), changed to count
  how often each piece of the game's code runs, and what misses in two caches as small as the
  console's (16 KB for code, 8 KB for data). A script turns that into time. It includes
  waiting for memory, but not the other chips being in the way on the bus.
- **VU1 and the graphics chip**: from how many faces and pixels a picture has, and how many
  cycles the VU1 program takes for each kind of face. This counts the map and the clouds, but
  not players, flashlights, grass, waves and glow. For the graphics chip it is the roughest
  figure here.
- **Main memory**: what the game itself says is left (Start, "Controls").
- **Video and sound memory**: added up from the code and the files.
- **Not measured**: the processor for input and output with its 2 MB of memory, how busy the
  bus is, and VU1 and the graphics chip among many players.

The same method says 15.8 ms per picture for build 4, which is just enough for 60 FPS. On a
real console that build ran at more than 50. So the estimates seemed to fit roughly, but that
build worked very differently. For build 14 they leave much room at 60 FPS, and build 14.2 ran
at around 50 to 60 on a console. So something takes longer there at times than the estimates
say, or they leave it out. What it is has not been measured yet.

## Results on real devices

- **A real PlayStation 2**: **build 14.2 ran at around 50 to 60 FPS.** The report does not say
  on which map, with how many players, in which resolution, or whether it was online. Builds
  5 to 14.1 were not tested on a console. Before that, on a slim one, build 4 ran at more than
  50 in 480p, build 3 at nearly 60 in 720p, and builds 1 and 2 at 15 to 30 and about 47.
- **An Android phone with ARMSX2**: a full public server, 16 against 16, stayed at 60 FPS
  with a build around number 12. An emulator is a different machine, so this says little
  about the console.

## Which chip does what

| Chip | What it does here |
| --- | --- |
| **EE**, the main processor, 295 MHz | Rules, movement, the network, what is in view, the order of drawing, menus and texts |
| **VU0**, a vector unit that takes orders from the EE | Four numbers at a time: products of matrices, bodies that fall, bricks and pieces, waves, bending grass, shadows of players, comparing how high hills reach |
| **VU1**, a vector unit with a program of its own | Turns the faces of the map, players, weapons and clouds into triangles, with light, fog and perspective, while the EE is busy with the next picture |
| **GS**, the graphics chip | Fills the triangles, tests the depth, mixes the pictures for smooth edges, and adds glow, lens flare, motion blur and the light at night |
| **IOP**, the processor for input and output | Controller, memory card, the network adapter's driver, and passing sounds on |
| **SPU2**, the sound chip | Mixes 24 voices, with an echo on 20 of them |

VU1's program comes from [`tools/make_vu_program.py`](tools/make_vu_program.py), which puts the
instructions in an order without gaps. A new face of the map leaves it about every 30 cycles.

## One picture from start to end

1. The EE reads the controller and takes what the server has sent.
2. It moves the world on by the time that has really passed. Long steps are split, so that
   movement stays the same at any frame rate.
3. It looks which parts of the map are in view. A fan of 64 beams follows the ground away from
   the eye, and what is behind a hill or a wall is left out.
4. It writes a list of orders, up to 768 KB: which chunks of the map, where each part of a
   player is, and all texts and pictures.
5. DMA hands that list to VU1 and the GS, and **the EE starts with the next picture at
   once**. All of them work at the same time.
6. VU1 and the GS draw the map and the players, once for each sample of the smooth edges, each
   time a part of a pixel further. The GS mixes the results.
7. Light, water, smoke, the held weapon, glow and the display come on top.
8. The TV gets the picture in its next pause between two pictures, so it never tears.

The game measures how long all that takes, and picks more or fewer samples for the next
pictures. When a scene is heavy, there is also less grass, and there are fewer pieces.

## The parts of the game

**Map.** 512 x 512 columns, 64 blocks high, in 32 x 32 chunks. Only faces that one could see
are kept, and neighbours of the same colour share one. When a block changes, the chunks around
it are made again. Beyond 100 blocks, offline, blocks are twice as wide. Sunlight, soft corners
and shade are worked out ahead of time for each column.

**Water, grass and sky.** Within 30 blocks, the waves are real and go up and down. Blades of
grass stand within 14 blocks and move in the wind. Both are only for the eye: nobody can
hide in them. The clouds are flat boxes that drift.

**Night.** The scene is drawn in full colour first and moved aside. Then the picture starts
over in black, and the GS brings the colours back only where a flashlight, a shot or an
explosion shines. Up to 12 flashlights shine on the map at once, the nearest ones.

**Players and weapons.** Made from OpenSpades' voxel models. Each has the parts that the
desktop version has, and moves like in ZeroSpades. Shadows are drawn from the sun's side into a
small grid and put on the ground. Those who die fall as nine
points with bones between them. Between two
messages of the server, others move on smoothly, and small corrections take a moment.

**Pieces.** Up to 1024 small pieces and 384 tumbling bricks. A building that has lost its
ground breaks into up to 24 parts, and bursts where they land. All of that is for show. Only
the server decides which blocks go.

**Sound.** 100 sounds, all in the sound chip's own memory, and 69 of them a second time
without the high part, for what comes from behind a wall. The game feels for the walls around
the player and picks one of 7 sizes for the echo.

**Network.** The same connection code and ENet as OpenSpades, on lwIP. That keeps only two
packets at a time, so a thread of its own takes them away, with room for 128. The list of
servers comes from three sites over plain HTTP, and the last one is kept on the memory card. The
game compares its clock with the server's, so an emulator that runs too fast or too slow makes
nobody faster online.

**Display and menus.** The main menu, the server list, the settings and the keyboard on the
screen were written for the controller, and show its buttons as pictures. English, Spanish and
Brazilian Portuguese are in one file, [`translations.txt`](translations.txt).

**Controls and aim assist.** The assist only slows the right stick down while the crosshair
passes over an enemy that one can see. It never turns the view.
[The manual](README.md#settings) has the details.

**Checks.** The whole game also builds as a program for a PC, without graphics hardware. It
goes through rules, menus, network faults and drawing, and checks what comes out. Another
part joins a private server with two players.

| Code | Lines |
| --- | ---: |
| Compiled from OpenSpades' `Sources/`, without ENet | about 11,400 |
| Added there for this port, in 22 files | about 1,700 |
| Written for the console, `ps2/src` | about 24,000 |
| Checks on a PC, `ps2/host` | about 5,200 |

## What comes from OpenSpades and ZeroSpades

| From [OpenSpades](https://github.com/yvt/openspades) | From [ZeroSpades](https://github.com/siecvi/zerospades) | New here |
| --- | --- | --- |
| World, movement, climbing, digging and building | Pie menu and Teamplay, nearly as they are | Everything that draws, for VU1 and the GS |
| Guns, grenades, falling blocks, game modes | Which extensions servers offer today, and how they look | Sound, echo and muffled sounds on the SPU2 |
| Map and model files, the protocol, ENet | How weapons swing and reload, how others move and fall | Network adapter, server lists, clock against fast-forward |
| Models, sounds, fonts | Item bar, health bar, numbers for hits, night | Menus, keyboard and controls for a controller, aim assist |
| How light, fog, water, glow and lens flare look | Fixes for many bugs in the connection | One's own shadow, waves that go up and down, grass |

Changed in OpenSpades' own files, mostly only for this port: colours are stored for the
surface of the map only, because the desktop's 64 MB would be twice the console's memory.
Maps are unpacked piece by piece, and blocks that lose their ground are sorted with one table.
[README.md](README.md#what-is-openspades-and-what-is-new) lists every change, also those that
would help the desktop version.

## What limits it

- **Video memory is full.** At 480p there is room for two pictures, their depth, and one more
  for smooth edges and glow. In 720p there are neither smooth edges nor a depth buffer for the
  whole picture, so the scene is drawn in bands.
- **VU1 limits dense maps.** The more faces there are in view, the fewer samples the smooth
  edges get.
- **The main processor limits crowds**, but it has about half of its time left with 28 players
  at night.
- **Large maps** have to fit into about 32 MB together with the game. If one does not, the
  game says so and goes back to the menu.
- There is one map offline, without opponents, and maps cannot be loaded from USB.
