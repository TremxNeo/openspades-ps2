# All builds

What each build of the PlayStation 2 port brought, and what was wrong with it. To play, take the
newest one. The others are past test builds, for comparing and for finding out when something
changed. [BREAKDOWN.md](BREAKDOWN.md) says how much of the console the newest one uses.

| Build | Date | What it brought | Known faults and tests | Source |
| --- | --- | --- | --- | --- |
| 1 | 2026-12-25 | First version, offline only: walk, dig, build, rifle. The processor draws the map. | Ran on a real PS2 at 15 to 30 FPS. The picture warps when one looks down. No sound, no display, no models. | [7a9cbfa](https://github.com/TremxNeo/openspades-ps2/tree/7a9cbfae33d51bc875e13acde87630461ae71a7d) |
| 2 | 2026-12-25 | Correct perspective, held items, the display, sound, SMG and shotgun. | Ran on a real PS2 at about 47 FPS. | [c41f658](https://github.com/TremxNeo/openspades-ps2/tree/c41f658be6ab03558dde8dba2183b30257355ef3) |
| 3 | 2026-12-25 | New button layout, settings menu, map screen, 720p. | Ran on a real PS2 at nearly 60 FPS in 720p, with a dotted pattern, because 720p had 16-bit colour. | [5a7fae1](https://github.com/TremxNeo/openspades-ps2/tree/5a7fae1674b1a71e3f0052b66f3104f71e73e0f8) |
| 4 | 2026-12-25 | Full colour in 720p, shadows, fog, waves, glow, lens flare, flashlight. | Ran on a real PS2 at more than 50 FPS, as the last one before 14.2. Blurry, and distant edges flicker. | [5947df9](https://github.com/TremxNeo/openspades-ps2/tree/5947df938e3fb5046a71820416e83bdc142cd3d1) |
| 5 | 2026-12-25 | Online play with a main menu and a server list. The map is drawn as polygons with VU1, much sharper. | The title is off centre. Without a network adapter it does not say what is wrong. The server list can freeze the game. | [94f07df](https://github.com/TremxNeo/openspades-ps2/tree/94f07df2a9b6c2cbe17cbda94c8e1ecf0aab913e) |
| 6 | 2026-12-25 | The title in the middle, help when there is no network. | As build 5 for the server list. | [f3736a3](https://github.com/TremxNeo/openspades-ps2/tree/f3736a356b87a8a6ca7e93f08e2b3f45be48bb6c) |
| 7 | 2026-12-25 | Keeps looking for the network adapter, and says what is wrong with it. | The server list can freeze the game when its site fails, or when one opens it again. | [fe32f64](https://github.com/TremxNeo/openspades-ps2/tree/fe32f64eda2a23f35d2dcd059efd896463638b81) |
| 8 | 2026-12-25 | Three sites for the server list, and it no longer stops the game. | Slow on dense maps. | [1389176](https://github.com/TremxNeo/openspades-ps2/tree/1389176b40b452bc5231779e578a9f7b9e2e15d0) |
| 9 | 2026-12-25 | Dense maps need far fewer faces. | Some servers only let one watch. | [6e8e389](https://github.com/TremxNeo/openspades-ps2/tree/6e8e3895023078ae33235f1bdfd933b3755d79ab) |
| 9.1 | 2026-12-25 | Player Limit: servers with more than 32 places let one play. | See the note below. | a patch, in the archive of the past test builds |
| 10 | 2026-12-25 | Leaves out hidden parts of the map, players drawn by VU1, their shadows, smoother sights, echo, notices from servers, many fixes from ZeroSpades. | Flashes in the colours of the arms in 720p. Sometimes large grey areas for a single picture. | [86c8971](https://github.com/TremxNeo/openspades-ps2/tree/86c89715a5dd3c812624995100a1259a08b18629) |
| 10.1 | 2026-12-25 | No more flashes in 720p. | Sometimes large grey areas for a single picture. | [0a847de](https://github.com/TremxNeo/openspades-ps2/tree/0a847de300116634d6776cd584252ee92c392bfa) |
| 10.2 | 2026-12-25 | No more grey areas. One sees one's own shadow. Fast-forward in an emulator does not make one faster online. |  | [e59ad59](https://github.com/TremxNeo/openspades-ps2/tree/e59ad5921254a0feb30185f92442fa12ef032a4b) |
| 11 | 2026-12-25 | Aim assist, the flashlights of others, one's own body, bodies that fall, collapses in bricks, sparks, shells, clouds, quick messages, item and health bars, the Controls screen. | A pause when Controls opens for the first time. One's own splash in water covers half of the picture. | [45e1b36](https://github.com/TremxNeo/openspades-ps2/tree/45e1b36063283e2213a9b61511e9292d789df4b3) |
| 11.1 | 2026-12-26 | Controls opens without a pause. | The splash, as in build 11. | [11e5b82](https://github.com/TremxNeo/openspades-ps2/tree/11e5b82d397b05af721166ccdd3fc952a2b739db) |
| 11.2 | 2026-12-26 | Only faster, above all among many players. | The splash, as in build 11. | [1899c11](https://github.com/TremxNeo/openspades-ps2/tree/1899c11e9a5f90e5599f37859a017116df99c140) |
| 12 | 2026-12-26 | Hiding the display, smoother movement of others, real waves, grass, 192 blocks of view offline, menus in Spanish and Brazilian Portuguese, the server list on the memory card. | The aim assist comes a moment too late, so one hardly notices it. | [c520aae](https://github.com/TremxNeo/openspades-ps2/tree/c520aae1199f3759d8363de14fb92aaca184a0f9) |
| 12.1 | 2026-12-26 | Buttons for the E and V keys that some servers ask for. Aim assist in three strengths. |  | [dc00f4b](https://github.com/TremxNeo/openspades-ps2/tree/dc00f4b2f6c1a07491a5ba61ddd18bb45101b35c) |
| 13 | 2026-12-26 | Night, a compass, names of teammates and pings on servers that have them, a chat log. | At night, one's own body is missing when one looks down. Markers that server scripts draw are all black. | [d3ddefc](https://github.com/TremxNeo/openspades-ps2/tree/d3ddefcb5afbc8ad4c300b51b4504d67d8e23fa5) |
| 14 | 2026-12-26 | One's own body at night, the lines of all shots on both maps, a switch for name tags, markers of server scripts in their colours. | Dead bodies slide on, probably as in every build since 11. The left stick can mark places on the team's maps by accident on some servers. | [87a78c2](https://github.com/TremxNeo/openspades-ps2/tree/87a78c27c9d4c3cf3cffadbc9f8aa2d3b79ed0b4) |
| 14.1 | 2026-12-26 | Dead bodies come to rest. The V key that some servers ask for is Select + R1 now, and the left stick no longer presses it. | Online, in an emulator that is slower at times, the player runs and shoots too fast for a moment when it gets faster again, probably as in all builds since 10.2. Others may take that for cheating. | [cd61be4](https://github.com/TremxNeo/openspades-ps2/tree/cd61be417b056d8e9f03ee1ae60f76db13e82092) |
| 14.2 | 2026-12-27 | Online, an emulator with uneven speed no longer makes the player too fast for moments. Servers see the platform as "PlayStation 2". | **Ran on a real PS2 at around 50 to 60 FPS**, the first one since build 4. The builds between were only tested in emulators. | [343342d](https://github.com/TremxNeo/openspades-ps2/tree/343342d3b8cd240ab4cdf5a6bc64a3a05fb15a9f) |
| **14.3** | 2027-01-02 | Pictures of the controller's buttons instead of their names, in all menus, hints and servers' messages. Maps that a server sends as ngmap, by [itxtoledo](https://github.com/TremxNeo/openspades-ps2/pull/1). Follows the protocol standard better, see below. | Only tested in an emulator so far. | `build-14.3` |

What build 14.3 changed for the protocol standard:

- A flashlight goes out when its player gets a new life.
- Players, dead bodies, tents and the intel hide the glare of a lamp, as blocks already did.
- A name that the server asks for on a marked player shows even with "Name tags" off.
- A change of team that a server should not send no longer ends the game.
- A beam that a server sends before the first map is kept.

All builds up to 9.1 freeze when anything goes wrong, for example when a server ends the
connection or throws one out, instead of saying so.
