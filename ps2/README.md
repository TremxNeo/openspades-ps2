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
| Left stick | Move. A light push walks quietly |
| Right stick | Look |
| R2 | Shoot, dig, throw. Block: hold and move to build a line |
| L2 | Block: place. Gun: aim. Spade: dig 3 blocks down |
| L1 / R1 | Previous / next item |
| Cross / Circle | Jump / crouch |
| L3 | Sprint, until you stop or use what you hold |
| R3 | Sneak |
| Square | Gun: reload. Block: copy the colour you aim at |
| Triangle | Spade / block |
| D-pad up | Map |
| D-pad left | Small map: near, far or off |
| D-pad right | Flashlight |
| D-pad down | Block: next colour. Hold it to choose one with the right stick |
| Start | Settings |
| Select | Show the controls, the detail level and the time per frame |

## Settings

L1 and R1 turn the pages of the menu. The first one has the speed of looking and
aiming, inverted looking, holding or pressing to crouch, the gun and respawning.
As in the desktop version, another gun is for the next life. D-pad left and
right choose it on the screen that you see after dying, too.

The second page is for the picture:

- **Video mode**: 480i, 480p or 720p. A new mode has to be confirmed within 12
  seconds, or the old one comes back. In 720p the game draws 640x720 pixels in
  full colour and the graphics chip doubles them sideways, because a full
  1280x720 picture does not fit into the 4 MiB of video memory.
- **Screen shape**: choose 16:9 if the TV stretches 480p to the whole screen.
- **Detail**: how fine the world is drawn. Automatic follows the speed.
- **View distance** and **field of view**.
- **Sun and shade**: shadows, bluish shade and darker corners.
- **Fog**: the desktop version's fog, clear nearby and bluish far away.
- **Water**: waves, and the sky's reflection in it.
- **Glow**, **lens flare** and **motion blur**, which the graphics chip draws. Only
  motion blur is off at first.

Settings are not saved yet.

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
- `surface_map.cpp`: one word per map column, for the renderer, with sunlight and
  shade worked out ahead of time.
- `atmosphere.cpp`: tables of what light, fog, water and the flashlight do to a
  colour, after the desktop version's shaders.
- `lens_flare.cpp`: after `GLLensFlareFilter`.
- `model.cpp`: turns KV6 models into triangles.
- `gfx_ps2.cpp`: graphics chip packets, built while the last one is drawn.
- `audio_ps2.cpp`: plays sounds on the SPU2 from its own thread.
- `map_wrapper.cpp`: falling blocks without the 16 MiB link table.
- `controls.cpp`, `menu.cpp`, `map_screen.cpp`: the controller, settings and map.
- `game.cpp`: the server's part of the rules for offline play.

Not ported yet: networking, other players, loading maps from USB.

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
