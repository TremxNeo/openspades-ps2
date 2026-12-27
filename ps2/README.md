# OpenSpades for PlayStation 2

OpenSpades as a PS2 homebrew ELF: join Ace of Spades 0.75 and 0.76 servers from
the main menu, or walk around, dig, build and try every weapon offline.

This port is not made or supported by the authors of
[OpenSpades](https://github.com/yvt/openspades), or of
[ZeroSpades](https://github.com/siecvi/zerospades), which it follows for what is new
online.

## Run it

Copy `openspades.elf` to a FAT32 USB stick and start it with your homebrew
launcher (for example wLaunchELF). The map, models and sounds are built into the
ELF, so no other files are needed.

The picture is **480p** at first, which needs a component cable. **Hold TRIANGLE
while the game starts** for interlaced output instead, whatever is saved.

In an emulator based on PCSX2, start the ELF directly. Its frame rate says little
about the console's, because a few things that are quick on the console are slow
there and the other way round.

For online play, switch on the emulator's PS2 network adapter, which is off at
first ("DEV9 Ethernet", with the API "Sockets"). In ARMSX2 on Android:

- 3.0.6: start the game, open **Servers**, and tap the pause button, then
  Features, Network Play. Set "PS2 network mode" to "Online (Sockets)", tap Apply
  and confirm. If you start the ELF with the file picker, not from the library,
  3.0.6 shows this setting next time but does not use it. Apply "Off" and then
  "Online (Sockets)" again.
- 3.0.5 and before: Settings, Network, "Enable DEV9 Ethernet".

The Servers page finds the adapter a few seconds after it is switched on. If there
is none, the page says what the game sees. The line in brackets has the details:
the driver that did not start and its answer, three registers of the expansion bay
(revision, slot, power), two of the adapter's own chip (revision, parts), whether
another driver is there already, and how often the game has looked. A revision of 0
means that the emulator itself offers no adapter, and no game can change that.

## Play online

The PS2 needs a network cable to a router, or to a PC that shares its internet
connection. The game starts the network when you open **Servers** for the first
time. Offline play never needs it.

- **Address**: if uLaunchELF's network settings are on a memory card
  (`SYS-CONF/IPCONFIG.DAT`), the game takes its address from there, and asks the
  gateway for names. Otherwise the router chooses (DHCP). "Network" on the page
  "Online" of the settings switches to automatic for everything, and the game does
  so by itself if nobody answers with uLaunchELF's settings. If the network's name
  servers do not answer, the game asks 1.1.1.1 and 8.8.8.8.
- **Servers** puts three lists together: services.buildandshoot.com (the one that
  the desktop version shows), checkpoint.aos.coffee and notaburner.mooo.com. If
  one of them is down, the others are enough. If all are, the game keeps the last
  list, says what is wrong, and tries again by itself. Select sorts by players,
  ping or name, and Triangle gets the lists again. The last list is kept on a memory
  card, if there is one, so there is something to choose from at once.
- **Square** there is for typing an address, such as `aos://1234567890:32887`,
  `10.0.0.2` or a name with a port. It works without a list. L1 chooses the
  version.
- **A friend's game**: in a build with `WEBRTC=1`, Square takes a code, too, such as
  `HK4M-7TRW`, with the password after a blank if there is one. See "Play with a friend"
  below.
- Choose a team and a gun, then press Cross. Start has the same screen under
  "Team and gun", and "Leave the server".
- **Select** shows the scores and the chat. Square writes to everybody there and
  Triangle to your team. Select again swaps the keyboard for ready-made lines.
  **D-pad up** on that screen opens the chat log with the last 300 lines: up and down
  scroll, L1 and R1 turn a page.
- The name is "PS2Player" until you change it on the page "Online".
- After joining a team, the game says "Joined from a PS2" in the chat once.
  "When joining" on the same page turns that off.

Servers that ask which program this is get the answer OpenSpades on "PlayStation 2". Maps, players, blocks and shots follow the server's rules, as on the
desktop.

Of the protocol extensions that newer servers offer, this version has:

- **Player Limit**: up to 255 players. Without it, some servers only let you watch.
- **Message Types**: a server can show notices, warnings and errors in a box.
- **Kick Reason**: the server list says why a server has thrown you out.
- **Flashlight**: everybody sees who has one switched on, and what it shines on. The server
  can give each its own colour, width and reach.
- **Pie Menu**: a server can replace the quick messages with its own.
- **Damage Markers**: the server says how much a hit has hurt. The number goes up from
  where you have hit. For servers without it, the game shows what the gun should do.

- **Teamplay**: on servers that allow them, a compass at the top, your teammates'
  names and arrows above them, through walls too, the outlines of players that the server
  has marked, and pings: marks on a place or a player that your team sees for a while. A
  server chooses which of these there are, and without its permission there are none.
  "Compass and team" on the page "Online" hides them, and "Name tags" only the names, or
  the names and the arrows.
- **Daytime and Weather**: a server can make it night. It is then dark except where a lamp,
  a shot or an explosion lights the map, and D-pad right is your flashlight. The first
  version of this extension has no weather yet, only the time, so neither has the game.

The active desktop version, [ZeroSpades](https://github.com/siecvi/zerospades), is the
reference for which extensions there are and how they look.

### Play with a friend

A game that somebody hosts at home cannot normally be reached from outside. Somebody has to
open a port in the router, and many internet providers do not even allow that. A build with
`WEBRTC=1` (see "Build") can join such a game by its code instead, without an address and
without any port being opened. Hosts are games and servers that use
[ngnet](https://github.com/ngspades/ngnet), and speak the protocol of 0.75 or 0.76 inside.

- The code finds the host through [Atyha](https://github.com/ngspades/atyha): both leave
  each other sealed messages on four public Nostr relays, `nos.lol`, `relay.primal.net`,
  `relay.nostr.net` and `relay.snort.social`. One that answers is enough. They are not told
  the code and cannot read the messages, but they see your address, as everything does that
  one connects to.
- Then the two connect directly, with WebRTC: ICE finds a way through both routers, with the
  help of public STUN servers, and DTLS encrypts everything.
- If both routers are of the strictest kind ("symmetric"), there is no direct way. The host
  would need a TURN server then.
- The console can join, but not host. Its ping is not shown in such a game.
- The host learns your address, as with every server.

A password decides who gets in, so use one if it matters. "Save settings" keeps the last
code with its password, like any address that you have typed, as plain text on the memory
card. The keys are made from numbers that the console collects from when buttons are pressed
and packets arrive. That is the best that it has, but a newer machine has a much better
source. Do not send secrets in the chat.

## Controls

**Controls** in the main menu shows them on a drawing of the controller.

| Button | Action |
| --- | --- |
| Left stick | Move. A light push walks quietly |
| Right stick | Look |
| R2 | Shoot, dig, throw. Block: hold and move to build a line |
| L2 | Block: place. Gun: aim. Spade: dig 3 blocks down |
| L1 / R1 | Previous / next item |
| Cross / Circle | Jump / crouch |
| L3 | Sprint, until you stop or use what you hold |
| R3 | Online: quick messages, see below |
| Square | Gun: reload. Block: copy the colour you aim at |
| Triangle | Spade / block |
| D-pad up | Map |
| D-pad left | Small map: near, far or off |
| D-pad right | Flashlight |
| D-pad down | Block: next colour. Hold it to choose one with the right stick. Anything else: copy the colour you aim at, a PC's E key, see below |
| Start | Menu and settings |
| Select | Offline: the controls, and the time per frame. Online: scores and chat |
| Select + Square | Hide the display, for pictures and videos, or show it again |
| Select + R1 | A PC's V key, for servers that ask for it, see below |

While you watch others online, L1 and R1 choose whom.

**Keys that servers ask for**: some servers have doors, lifts and other things that wait for
a key of the PC version, such as "Press [E] to open". A server cannot see keys. It sees what
they do: E copies a colour, and V walks quietly. Here, D-pad down is E, or Square with a
block in your hands. V is Select + R1. On servers with piqueserver's `markers.py`, twice V,
which is holding Select and pressing R1 twice, shows your team on their maps where you look.
Moving the left stick never does that by accident. When the server's texts name such a key,
the game writes the PS2's button there instead.

**Quick messages**: hold R3, point at one with the right stick, and let go of R3. L1 and R1
turn to the next ring. They go to your team, unless you look at somebody: then it is
something for that teammate alone, or a taunt that everybody can read. On servers with
Teamplay some of them put a mark on the place that you look at, too. To say nothing, let
the stick go back to the middle first. On a touch screen, tap R3 instead: the menu stays
open, Cross says it, and Circle closes it.

The map shows your teammates with their names. Where many are close together, only the
nearest to you have one. Lines on it and on the small map are shots, those of both teams, as
in OpenSpades.

## Settings

L1 and R1 turn the pages of the menu. **Save settings** on each page writes them to
a memory card, as `SYS-CONF/OPENSPADES.CNF`. The only other thing that the game writes is
the list of servers, by itself, as `SYS-CONF/OPENSPADES.LST` next to it (up to 16 KB).

**Language** on the page "Controls" switches between English, Spanish and Brazilian
Portuguese. At first it is the language of the console. What servers and players write
stays as it is.

The page "Controls" has the speed of looking and aiming, the aim assist, inverted
looking, and holding or pressing to crouch. As in the desktop version, another gun is for the
next life. D-pad left and right choose it on the screen that you see after dying,
too. Three more switches are there: the FPS counter, the numbers for hits, and "Echo and
walls", which makes sounds echo in rooms and tunnels, and dull when they come from
behind something.

**Aim assist** is Off, Light, Medium or Strong. Medium is what you get unless you change it,
online as well: others there have a mouse. The view turns up to 40, 60 or 75% more slowly
while the crosshair passes over an enemy, and the stronger ones begin a little further
beside the enemy. If the enemy walks and you turn along, only what is faster than the enemy
slows down. That is all. It never turns the view, follows anybody or shoots, and it only
knows enemies that you can see yourself, not those behind walls or in thick fog. A server
may have a rule against any help with aiming. Ask there, or switch it off.

The page "Graphics":

- **Video mode**: 480i, 480p or 720p. A new mode has to be confirmed within 12
  seconds, or the old one comes back. In 720p the game draws 640x720 pixels in
  full colour and the graphics chip doubles them sideways, because a full
  1280x720 picture does not fit into the 4 MiB of video memory.
- **Screen shape**: choose 16:9 if the TV stretches 480p to the whole screen.
- **Smooth edges**: draws the world 2 or 4 times, each a part of a pixel further, and
  mixes the pictures, against jagged and flickering edges. Automatic does as much
  as there is time for. In an emulator the graphics chip seems to take no time at
  all, so there it depends on how much is in view, and online on whether the game
  runs in slow motion. 720p has no memory for it. Through the sights of a gun there is
  less to draw, so automatic goes up to 8 times there.
- **Distance online** and **distance offline**: how far you see. Online, 128 blocks are
  the most, as in the desktop version, so nobody sees further than the others. Offline it
  can be 192. Through the sights of a gun, it is 128 at least.
- **Field of view**.
- **Sun and shade**: shadows, bluish shade and darker corners.
- **Fog**: the desktop version's fog, clear nearby and bluish far away.
- **Water**: waves, and the sky's reflection in it. For 30 blocks around you, they are
  real waves that go up and down. They only change the look: where one can walk and
  what a shot hits stays the same.
- **Grass**: short blades on green ground within 14 blocks, which move in the wind. They
  never reach up into your view, so nobody can hide in them. When a scene takes much time,
  there are fewer.
- **Clouds**: blocky ones that drift and hide the sun.
- **Glow**, **lens flare** and **motion blur**, which the graphics chip draws. Only
  motion blur is off at first.

Offline, **Time of day** on the page "Game" switches between day and night. Online, only the
server decides.

"Controls" in the menu that Start opens ends with how long the game and the graphics
take, and how much of the map is drawn. That helps to find out why a map is slow.

Pieces of blocks, bricks, sparks, shells and smoke are for show. Only the server decides
which blocks go and who is hit. When a scene leaves little time for them, there are fewer.

If the sound chip cannot be started, the game says so on the screen and runs
without sound.

## What is OpenSpades and what is new

Compiled from `Sources/` as it is, or nearly: the world, player movement and
climbing, spade, block building, rifle, SMG, shotgun, grenades, VOXLAP map loading,
KV6 model loading, the game modes, the connection to a server with its packets
(`Client/NetClient`), and the libraries ENet and JsonCpp.

Changed in `Sources/`, nearly always only when `OPENSPADES_PS2` is defined:

- `Client/GameMap.*`: colours are stored for surface voxels only
  (`Client/PS2ColorStore.h`). The desktop array is 64 MiB; the PS2 has 32.
- `Client/NetClient.*`: answers the server while a map is unpacked, and gives up
  cleanly if the map does not fit into the memory.
- `Core/RandomAccessAdaptor.*`: frees the part of the unpacked map that has been
  read already.
- `Client/World.cpp`: sorts blocks that fall into buildings with one table
  (`Client/PS2BlockTable.h`), not with an allocation for every block.
- `Core/Math.cpp`: the random generator has a fixed seed.
- `Client/Player.cpp`: sets a flag that was read before it was ever set. This one is
  for the desktop version, too.
- `Client/NetClient.cpp`, `Client/GameProperties.h`, `Client/World.h`, for the desktop
  version, too: the server's list of extensions is read with its version numbers.
  Leaving them out took versions for extensions, so a server that offers several
  never heard that this version supports Player Limit. Players above number 32 are no
  longer ignored, and there can be 255.

Fixed in the same files, for the desktop version, too. ZeroSpades had found nearly all
of them, and its changes are the model for these:

- When a server moved a player to another team, the connection ended with an error. An
  impossible gun number ended it as well.
- Somebody who carried the intel when you joined was given the wrong one.
- Blocks outside the map, and lines of blocks across its edge, damaged the memory. One
  could build out there, too.
- A direction of zero length from the server made a player's view unusable.
- Spectators fell and moved like players, and a reload went on after death.
- The map comes a little sooner from servers that are far away.

Fixed there, too, but not in ZeroSpades: when a server draws several lines of blocks over each
other at the same moment, the first one stays in front, as on the server. The markers of
piqueserver were all black before.

Carried over by hand, because the originals are scripts or need the desktop
client: how held items move, aim, recoil and reload (`view_weapon.cpp`, from
`ClientPlayer` and the weapon skins), how players look, with one's own body below the
camera (`bodies.cpp`), the display (`hud.cpp`), chat, scores and the choice of a team (`messages.cpp`,
`online_screens.cpp`), the main menu and the server list (`app.cpp`,
`server_list.cpp`), and block fragments, smoke and falling blocks (`effects.cpp`).

From [ZeroSpades](https://github.com/siecvi/zerospades), which is under the same licence:

- The pie menu with its rings and messages, Copyright (c) 2026 Francois ND
  (`Sources/Client/PieMenu.*` nearly as it is, `pie_menu.cpp` for a controller).
- How weapons swing, kick and are reloaded (`view_weapon.cpp`), after PTrooper's
  animations, and most movements of other players (`bodies.cpp`), also how they turn.
- How bodies fall (`corpse.cpp`, after its `Corpse`).
- Teamplay (`Sources/Client/Teamplay.*`, `team_marks.cpp`) and what night looks like.
- The items and the health bar (`hud.cpp`) with their pictures
  (`Resources/Gfx/Hotbar/`), and the numbers for hits (`damage_numbers.cpp`).

Written for the PS2, in `ps2/src/`:

- `game.cpp`: what both kinds of play share. `online_game.cpp` lets a server decide,
  and `offline_game.cpp` has the server's part of the rules for one player.
- `world_view.cpp`, `block_mesh.cpp`: which parts of the map are in view, and the
  visible faces of its blocks in chunks of 16x16 columns.
  Neighbouring blocks of the same colour share a face, except close to the eye. With more
  than 128 blocks of view, what is further away than 100 has blocks twice as wide, so
  there are about as many faces as without that.
- `horizon.cpp`: leaves out what is behind hills and walls. It goes outwards from the
  eye in 64 directions and remembers how high the ground hides everything behind it.
- `dots.cpp`: up to 1024 pieces of broken blocks. The vector unit VU0 moves them, works
  out where they are in the picture and mixes their colour with the fog, with four
  numbers at a time.
- `bricks.cpp`: up to 384 tumbling cubes: collapsing buildings, shells from guns, and
  larger pieces of blocks. VU0 turns them, lets them bounce off the map and draws them.
- `effects.cpp`: a building that has lost its ground breaks into up to 24 pieces, which
  fall, and burst into bricks and dust where they land.
- `flashes.cpp`: the light of explosions and shots on the map, players and weapons, in
  the way of the flashlights.
- `water.cpp`: the waves. VU0 works out where each corner of the water is, how it faces the
  sky, and its place in the picture.
- `grass.cpp`: where grass grows, and the blades, which VU0 bends in the wind.
- `language.cpp`, `translations.txt`: the menus in other languages. To correct one, or to add
  another, change that file. `tools/make_translations.py` makes a table of it.
- `clouds.cpp`: the clouds. VU1 draws them like the models of players.
- `controls_screen.cpp`: the drawing of the controller.
- `flashlights.cpp`: the flashlights of others. Rays in a cone find what they shine on, and
  the graphics chip adds the light to what is drawn there already.
- `aim_assist.cpp`: how close the crosshair is to an enemy that one can see, and how fast
  that one passes by. What it does is in `Controls::Look`: the stick turns the view more
  slowly.
- `key_names.cpp`: finds a PC's keys in the texts of servers.
- `team_marks.cpp`: the compass, the names of teammates, the outlines of marked players, and
  pings.
- Night (`Gfx::Darken` in `gfx_ps2.cpp`): the scene is drawn in its full colours first, with
  how far one's own flashlight reaches in the alpha channel. Then the graphics chip copies it
  to spare video memory, starts over in black, and adds the picture back only where some
  lamp, shot or explosion lights it. The same corners of `flashlights.cpp` and
  `flashes.cpp` that light the map by day say where.
- `map_tracers.cpp`: the lines of shots on both maps, after `MapViewTracer`.
- `pace.cpp`: an emulator that cannot keep up runs in slow motion, together with the
  console's clock. Online, the game compares that clock with the server's. Then it
  moves on by the time that has really passed, and the FPS counter shows how many
  pictures there really are in a second. It works the other way, too: an emulator's
  fast-forward does not make anybody faster online. For the first moment after it has
  been switched on, the game can get a few seconds ahead of the server, and then waits
  for it. When the emulator gets slower and faster again all the time, the game only makes
  up for time that is gone for sure, so nobody sees the player run too fast. Lost and late
  packets change next to nothing.
- `tools/make_vu_program.py`: writes the programs for the vector unit VU1, which turns
  those faces, and players and what they hold, into polygons while the CPU does
  something else.
- `math_ps2.cpp`, `fast_math.h`: a few functions such as `floorf`, which take several
  times as long in the C library, and are called thousands of times per picture.
- `vu0.h`: which code uses the vector unit VU0. Besides debris it moves falling bodies
  (`corpse.cpp`), places players and what they hold (`model.cpp`, `gfx_ps2.cpp`, the
  products of matrices in `Sources/Core/Math.cpp`), draws the shadows of players into
  their pictures (`shadow.cpp`) and compares how high hills reach (`horizon.cpp`). It
  takes orders from the main processor for that, one after the other, so it is a quicker
  way to calculate and not a second worker. Only the main thread may use it. With
  `-DPS2_WITHOUT_VU0` nearly all of that is done in plain C++, with the same results.
- `gfx_ps2.cpp`: graphics chip packets, built while the last one is drawn.
- `surface_map.cpp`: one word per map column, with sunlight and shade worked out
  ahead of time.
- `atmosphere.cpp`: tables of what light, fog, water and the flashlight do to a
  colour, after the desktop version's shaders.
- `smoothing.cpp`: how many pictures "Smooth edges" mixes, from the time they take.
- `lens_flare.cpp`: after `GLLensFlareFilter`.
- `model.cpp`: turns KV6 models into triangles.
- `shadow.cpp`: the shadows of players. It looks at a player from the sun, where every
  face of the map that the sun can reach is a square, and draws each part into those.
  One's own is there as well, which the desktop version leaves out in first person.
- `audio_ps2.cpp`: plays sounds on the SPU2 from its own thread.
- `room.cpp`: feels for the walls around the player in random directions, as
  `ALDevice` does for its echo, and whether something is between the player and a
  sound. If so, a second version of that sound is played, without its high part.
- `iop/echo/echo.c`: a small module for the second processor that switches on the
  sound chip's own echo, which `audsrv` does not use, and gives it one of 7 sizes.
- `network.cpp`: looks up names and gets pages over plain HTTP. Every step has a
  time limit and can be given up, so the game never waits for the network.
  PS2SDK's `fcntl(O_NONBLOCK)` reports success but does nothing, so sockets are
  switched with `FIONBIO`.
- `network_ps2.cpp`, `enet_socket.c`: the network adapter, with lwIP on the EE. It
  keeps only two packets per socket, so a thread of its own takes them away.
- `iop/adapter_probe.c`: a small module for the second processor that reads those
  registers when a driver does not start.
- `map_wrapper.cpp`: falling blocks without the 16 MiB link table.
- `controls.cpp`, `menu.cpp`, `keyboard.cpp`, `map_screen.cpp`, `settings.cpp`: the
  controller, settings, the keyboard on the screen, and the map.

Written for the PS2, too, in `ps2/webrtc/`, and only in a build with `WEBRTC=1`:

- `rtc.cpp`: ngnet and Atyha are written for
  [libdatachannel](https://github.com/paullouisageneau/libdatachannel), which with its own
  libraries is too much for this console. This is the part of its C interface that they
  use, so both are compiled as they are. One thread does everything.
- `sctp.cpp`: the messages of WebRTC's data channels (RFC 9260, 8831 and 8832), reliable or not.
- `secure.cpp`: DTLS for the game and TLS for the relays, with Mbed TLS.
- `web_socket.cpp`: the connection to a relay (RFC 6455).
- `ice.c`: lets libjuice, which finds the way to the other side, use that one thread.
- `room.cpp`: reads the codes. `net_client.h` puts such a game in the place of ENet's
  functions for `NetClient`, which does not see a difference.
- `system_ps2.cpp`: time from a time server, random numbers, names, sockets and threads.
  `ps2/` has the few headers that PS2SDK lacks.

Not ported yet: loading maps from USB.

The bundled map is the grey title screen backdrop; it is tinted by height when
it loads.

## Build

You need [ps2dev](https://github.com/ps2dev/ps2dev) (`PS2DEV`, `PS2SDK` and
`GSKIT` set, its programs for the EE, the IOP and the VUs in `PATH`), Python 3 with numpy and Pillow, and ffmpeg.

    (cd Resources && ./downloadpak.sh)   # OpenSpades' own models, sounds, fonts
    make -C ps2                          # ps2/build/openspades.elf
    make -C ps2 host                     # the same game on a PC, for the checks

    ps2/webrtc/get.sh                    # only for joining a friend's game by its code:
    make -C ps2 clean                    # the libraries for it, always the same versions
    make -C ps2 WEBRTC=1                 # the same for `host`

    cd ps2
    mkdir -p build/shots
    build/host ../Resources/Maps/Title.vxl build/gen/assets.bin build/shots

With the address of a server as the next argument, the checks for online play run
instead. They join with two players who move, shoot and change the map in ways that
only a private server should have to put up with. Start
[piqueserver](https://github.com/piqueserver/piqueserver) on your own PC for that,
with `speedhack_detect = false` and `rubberband_distance = 1000`, and use
`aos://127.0.0.1:32887`. Never use somebody else's server. Two more arguments after the
address are for servers with a script: `extensions` for `host/exttest.py`, which offers
every extension and sends some of them wrong, and `markers` for piqueserver's own
`markers.py`. Start the server again before each run.

In a build with `WEBRTC=1`, `room "<code> <password>"` as the last two arguments joins your
own private game by its code, first with a wrong password.

PS2SDK's linker script does not mention the tables that C++ needs to handle an
exception, and `--gc-sections` throws them away. Every error would then end the program
instead of showing a message, so the Makefile makes a linker script that keeps them.

## Licence

The code is GPL version 3 or later, like OpenSpades (see `LICENSE`). The models,
sounds and fonts come from OpenSpades' non-GPL package and are not part of this
repository. Keep its licence, [ASSETS-LICENSE.md](ASSETS-LICENSE.md), with every copy
of the ELF. It allows sharing them only as part of a free, non-commercial, open-source
game, and never the sound files on their own.

[THIRD-PARTY.md](THIRD-PARTY.md) lists the libraries in the ELF.
