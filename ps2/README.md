# OpenSpades for PlayStation 2

OpenSpades as a PS2 homebrew ELF. This version is for offline play: walk around
the map, dig, build and try every weapon. Online play comes later.

## Run it

Copy `openspades.elf` to a FAT32 USB stick and start it with your homebrew
launcher (for example wLaunchELF). The map, models and sounds are built into the
ELF, so no other files are needed.

The picture is **480p**, which needs a component cable. **Hold TRIANGLE while
the game starts** for interlaced output instead.

## Controls

| Button | Action |
| --- | --- |
| Left stick / right stick | Move / look |
| Cross / Circle | Jump / crouch |
| L3 / R3 | Sprint / sneak |
| R1 | Shoot, dig, build, throw |
| L1 | Gun: aim. Spade: dig 3 blocks. Block: build a line |
| L2 / R2 | Previous / next tool |
| Triangle | Spade / block |
| Square | Gun: reload. Block: copy the colour you aim at |
| D-pad | Block: choose a colour. Gun: rifle, SMG or shotgun |
| Start | Respawn with full supplies |
| Select | Show the controls, the detail level and the time per frame |

If the sound chip cannot be started, the game says so on the screen and runs
without sound.

## What is OpenSpades and what is new

Compiled from `Sources/` as it is: the world, player movement and climbing,
spade, block building, rifle, SMG, shotgun, grenades, VOXLAP map loading and KV6
model loading.

Changed in `Sources/`, only when `OPENSPADES_PS2` is defined:

- `Client/GameMap.*`: colours are stored for surface voxels only
  (`Client/PS2ColorStore.h`). The desktop array is 64 MiB; the PS2 has 32.
- `Core/Math.cpp`: the random generator has a fixed seed.

Carried over by hand, because the originals are scripts or need the desktop
client: how held items move, aim, recoil and reload (`view_weapon.cpp`, from
`ClientPlayer` and the weapon skins), the display (`hud.cpp`), and block
fragments, smoke and falling blocks (`effects.cpp`).

Written for the PS2, in `ps2/src/`:

- `world_view.cpp`: the world renderer. The CPU draws the map as vertical planes
  through the eye, and the graphics chip puts them on the screen with correct
  perspective in every direction, straight up and down included. The number of
  planes follows the speed, so detail drops before the frame rate does.
- `surface_map.cpp`: one word per map column, for the renderer.
- `model.cpp`: turns KV6 models into triangles.
- `gfx_ps2.cpp`: graphics chip packets, built while the last one is drawn.
- `audio_ps2.cpp`: plays sounds on the SPU2 from its own thread.
- `map_wrapper.cpp`: falling blocks without the 16 MiB link table.
- `game.cpp`: controls, and the server's part of the rules for offline play.

Not ported yet: networking, other players, menus, loading maps from USB.

The bundled map is the grey title screen backdrop; it is tinted by height when
it loads.

## Build

You need [ps2dev](https://github.com/ps2dev/ps2dev) (`PS2DEV`, `PS2SDK` and
`GSKIT` set), Python 3 with numpy and Pillow, and ffmpeg.

    (cd Resources && ./downloadpak.sh)   # OpenSpades' own models, sounds, fonts
    make -C ps2                          # ps2/build/openspades.elf
    make -C ps2 host                     # the same game on a PC, for the checks

    cd ps2
    build/host ../Resources/Maps/Title.vxl build/gen/assets.bin build/shots

## Licence

The code is GPL version 3 or later, like OpenSpades (see `LICENSE`). The models,
sounds and fonts come from OpenSpades' non-GPL package and are not part of this
repository. Keep its `LICENSE.md` with every copy of the ELF. It allows sharing
them only as part of a free, non-commercial, open-source game, and never the
sound files on their own.
