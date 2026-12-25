# OpenSpades for PlayStation 2

An offline first cut of OpenSpades as a PS2 homebrew ELF. Online play is the
next step.

## Run it

Copy `openspades.elf` to a FAT32 USB stick and start it with your homebrew
launcher (for example wLaunchELF). The map is built into the ELF, so no other
files are needed.

The picture is **480p**, which needs a component cable. **Hold TRIANGLE while
the game starts** for interlaced output instead.

## Controls

| Button | Action |
| --- | --- |
| Left stick / right stick | Move / look |
| Cross / Circle | Jump / crouch |
| L3 / R3 | Sprint / sneak |
| R1 | Dig, build, shoot, throw |
| L1 | Spade: dig 3 blocks. Blocks: drag a line |
| L2 / R2 | Previous / next tool |
| Triangle | Spade / blocks |
| Square | Reload (rifle), pick the colour you aim at (blocks) |
| D-pad | Block colour |
| Start / Select | Respawn / show controls |

## What is OpenSpades and what is new

Compiled from `Sources/` unchanged: the world, player movement and climbing,
spade, block building, rifle, grenades and VOXLAP map loading.

Changed in `Sources/`, only when `OPENSPADES_PS2` is defined:

- `Client/GameMap.*`: colours are stored for surface voxels only
  (`Client/PS2ColorStore.h`). The desktop array is 64 MiB; the PS2 has 32.
- `Core/Math.cpp`: the random generator has a fixed seed.

Written for the PS2, in `ps2/src/`:

- `render.cpp`: a column voxel renderer at 320x224 (the desktop renderers need
  OpenGL, or SSE and several cores).
- `map_wrapper.cpp`: falling blocks without the 16 MiB link table.
- `game.cpp`: does the server's part of block actions for offline play.
- `main_ps2.cpp`, `hud.cpp`: video, controller and on-screen text.

Not ported yet: networking, sound, player and weapon models, other weapons,
menus, loading maps from USB.

The bundled map is the grey title screen backdrop; it is tinted by height when
it loads.

## Build

With [ps2dev](https://github.com/ps2dev/ps2dev) installed (`PS2DEV`, `PS2SDK`
and `GSKIT` set):

    make -C ps2          # ps2/build/openspades.elf
    make -C ps2 host     # the same game on a PC, without video or controller
    ps2/build/host Resources/Maps/Title.vxl /tmp/shots   # gameplay checks

## Licence

GPL version 3 or later, like OpenSpades (see `LICENSE`).
