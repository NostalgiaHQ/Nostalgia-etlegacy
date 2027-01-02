# Nostalgia's fork of ET: Legacy

This is [ET: Legacy](https://github.com/etlegacy/etlegacy) with the changes
[Nostalgia](https://github.com/NostalgiaHQ/Nostalgia) needs to run its servers and to play on them in a browser. It stays
under ET: Legacy's licence, the GNU General Public License version 3 (`COPYING.txt`). Everything else about the engine is
in `README.md`. The game's own files are not here: they belong to id Software and Splash Damage.

The branch `feat/nostalgia` is upstream's v2.86.2 (commit fdb40f87, 11 October 2026) plus the changes below, made from
December 2026 on.

## Where the browser client comes from

The WebAssembly port is from [wolfet-wasm](https://github.com/BuiltByTed/wolfet-wasm) (GPL-3.0, commit f884a2b3,
20 October 2026), moved from an older ET: Legacy to this one. **We left out its aimbots, its wallhack and the faster
rules of its Arcade mode**, on the client and the server. `misc/clean-check.sh` fails when a trace of them comes back.

## What is changed

**A server runs upstream's code.** Every change in what it is built from is inside `#ifdef __EMSCRIPTEN__`, and
`misc/server-check.sh` fails when one is not. The exception are later fixes of upstream's own, which we take before the
release they come in: `misc/upstream` keeps each as a patch, and the check knows them. Drop them when a new version of
upstream comes in. Our bots and the admins' relay are the additions: files of their own in `bots/` and `admins/`, built in
with `-DFEATURE_BOTS=ON`, which change no line of the game.

**Everything the player sees comes from upstream's code** too. `src/cgame` has only later fixes of theirs and one line
for the signs in the browser, which the same check covers; `src/ui` (but for the return value of one function), `src/renderer` and `src/renderercommon` are as
released. Keep it so: mend what the browser needs in `web/`, where its own code is.

The fixes we took, all from after v2.86.2:

| Upstream's commit | What it mends |
|---|---|
| 47470ba | A Windows server crashed when a program reads what it prints, as Nostalgia does. |
| 9192ffb (two parts) | Spectators could drop copies of an objective. A message made to do harm could be written past its end. |
| 6ce25b9, a132e50 | Three `ref` commands crashed the server when typed in its console, and its help left some out. |
| 394b409 | An engineer revived after a rifle grenade could not shoot. |
| 22ec7a7 | Hits were judged at the wrong moment for players whose picture stutters. |
| d657671 | A script error in a map ended a 64-bit Windows server. |
| 518815d (one part) | A line of the server's output had no end. |
| 30809d7 (one part), fc000a2 | A hurt friend coming into view was shown with full health. |
| 93b7e65, 95a8b85 | Needless collision checks for each step a player's own game predicts. |
| 140c589, 2bd3c0b, de058ab | The rifle grenade sat beside the rifle. |

| Where | Change |
|---|---|
| `cmake/ETLEmscripten.cmake` and other `cmake` files | The browser build, with the few libraries it needs (`web/third_party`). |
| `web/gl_fixed.c`, `web/include/GL/glew.h` | The desktop OpenGL the classic renderer uses, made of WebGL 2: matrices, two textures at once, alpha test, fog, a clip plane, vertex arrays, and its shader programs translated. |
| `web/page.c` | What the page and the game tell each other: keys, mouse, commands, the state of the game, and why it ended. The list is at the top of the file. |
| `web/hud.c`, `web/hud.h` | The link to a HUD and menus in the page: hides the game's own on request, sends commands, and calls the page's hooks. The list of hooks with every field is at the top of `web/hud.c`. |
| `web/hud_server.c` | The configstrings and the server's commands for the page, without what the player may not know of the enemy: his spawn points, and one on the map who may be in disguise. `web/hud_server_test.c` checks it without a game (the command is at its top). |
| `web/hud_cgame.c` | Inside `cgame`: hides the game's HUD, keeps its screens shut (a campaign's team screen too), and lets the debriefing ask for its numbers without drawing. |
| `web/hud_state.c` | Inside `cgame`: the numbers of the player's own HUD, by the rules of the game's. |
| `web/hud_marks.c` | Inside `cgame`: team mates, objectives and mortar requests for the compass and the map. |
| `web/hud_events.c` | Inside `cgame`: deaths, messages and things picked up, from every snapshot, also those a slow frame skips. |
| `web/hud_map.c` | Inside `cgame`: what stays the same for a map: bounds, layers, texts, weapons. |
| `web/signs.c`, `src/cgame/cg_view.c` | Inside `cgame`: pictures on a map's walls, where a server's pack has `signs/<map>.txt` and the shader `nostalgia/sign`. The one line in `cg_view.c` that draws them is for the browser only. |
| `web/size_cgame.c`, `web/size_ui.c` | A new size for the picture during a game (`Web_Resize` in `web/page.c`). |
| `web/modules.c`, `web/names_*.h`, `src/qcommon/vm.c` | `cgame` and `ui` are linked in, each under names of its own, and start anew for each map, as a desktop's do. A client plays only on servers built from the same commit. When a build stops at "duplicate symbol", run `misc/web-names.sh`. |
| `src/qcommon/net_ip.c` | The page carries the packets (`Module.netSend`, `Module.netRecv`), to and from the one server it is connected to. Nothing else is ever sent. |
| `src/sys/sys_main.c` | The browser calls each frame. A fatal error stops the game and tells the page (`Module.onStop`). |
| `src/qcommon/files.c`, `src/client/cl_main.c` | A server with `sv_pure` asks which pack the client's game code comes from. The built-in code names the pack on the server's list that holds the game's libraries. |
| `src/qcommon/common.c` | In the browser the page's clock paces the game, memory is smaller, and the page may start the game with up to 96 commands. A server takes 32, as upstream's: give it a settings file. |
| `src/sdl/sdl_glimp.c`, `sdl_input.c` | The renderer's own program does the brightness, so `r_gamma` works at once. The page locks and frees the mouse. |
| `cmake/ETLSetupFeatures.cmake` | `-DWEB_CJSON=ON` builds a server with the browser client's copy of cJSON. |

## The admins

`admins/relay.c`, built into the game's library with the bots. A program beside the server decides who may do what; the
game only passes things on. With the variable `nostalgia_relay` set to a secret, it prints who joins, leaves and begins, and
what a player sends with `/admin <code>` in the chat or as `admin` and `oa_...`, each line after the secret. The program
answers on the server's console: `oa_send`, `oa_tell`, `oa_news`, `oa_drop`, `oa_team`, `oa_slay` and `oa_vote`. The lines are at the top
of the file. Without the variable none of this is there.

## The bots

Written from nothing for Nostalgia. **Nothing in `bots/` comes from Omni-Bot**, which has no licence: no code, script or
waypoint file. Build with `-DFEATURE_OMNIBOT=OFF`, so that its interface in `vendor/Omnibot` is not built in either.

| Where | What |
|---|---|
| `bots/bots.cmake` | Adds the bots to the game's library, and calls the game's own `vmMain` `G_vmMain`. |
| `bots/game/entry.c` | The library's entry point: passes everything on to the game, and gives the bots their turn. |
| `bots/game/bots.c` | Each bot's turn, and what stands, fell and was built, for the way finder. |
| `bots/game/roster.c` | How many bots, on which side, how skilled, and which class the side lacks most. |
| `bots/game/skill.c` | The five levels of skill, from Recruit to Veteran, in one table. |
| `bots/game/see.c`, `look.c`, `fight.c` | What a bot sees, hears and calls out; how fast it turns; whom it shoots at, how steadily, with what. |
| `bots/game/throw.c` | Works out the arc of what is thrown: hand grenades, the rifle's grenade, the marker for an air strike and the covert's smoke; runs from what is about to go off. |
| `bots/game/heavy.c` | The soldier's rocket and mortar, the machine gun that is set up lying down, and the covert's scope. |
| `bots/game/satchel.c` | The covert's satchel charge: who carries one, and when to set it off. |
| `bots/game/team.c` | A mind for each side: its main effort, who goes for it and who holds, when they gather and set off together, another way after three failures, and the class it lacks. When the way to what ends the map is opened, when everybody comes to the charge there, and who builds a crossing or blows up a manned nest. |
| `bots/game/call.c` | The voice menu: who comes when someone calls for a medic, ammunition, an engineer or company, and the bots' own calls. |
| `bots/game/shun.c` | Places to walk round: mines a side knows of, and where a bot got stuck. And where many of a side fell lately: those who attack look for another way. Places where a mine went off are kept for long. |
| `bots/game/tally.c` | Counts how a match went, for tests: `bots_tally 1`. Counts anyone, not only our bots. |
| `bots/game/mine.c` | Picks places for mines on the enemy's way, for the side that defends. |
| `bots/game/mount.c` | The machine guns that stand on the map: which is worth manning, and what whoever mans one does. A side that only has to hold keeps somebody behind one of its own. |
| `bots/game/spot.c` | The field ops' binoculars: calls for shells on those who are far away. |
| `bots/game/aims.c`, `task.c`, `act.c` | What the map asks of each side, read from the map's own triggers; what each bot does about it; how it builds, blows up, defuses, revives and supplies. |
| `bots/game/walk.c`, `leap.c` | Walks along a way: corners, doors, water, other players, getting free. Drops, jumps and ladders. |
| `bots/nav/map.cpp`, `space.cpp` | Reads the solids of a map file, and tells what a player's box fits through. |
| `bots/nav/mesh.cpp`, `links.cpp` | Makes the navigation mesh in squares, on threads of its own when a map starts, and finds the drops, jumps and ladders between its parts. A square is made again when something in it changes. |
| `bots/nav/store.cpp` | Keeps finished squares, so that the next round starts at once: `legacy/bots/<map>.nav` under `fs_homepath`. A file of another map or a damaged one is refused and made again. |
| `bots/nav/nav.h` | What the game may ask: a place to stand, a way, a straight line. |
| `bots/tools/navtool.cpp` | The same without a game: checks a map file and draws its mesh and a way (`cmake --build . --target navtool`). |
| `bots/third_party/recastnavigation` | Recast and Detour 1.6.0 (commit 6dc1667f), unchanged, zlib licence. |

Settings: `bots_count`, `bots_team` (`axis`, `allies`, or empty for even teams) and `bots_skill` (1 to 5, or `2 4` for a mix).
For testing: `bots_class` (one class for all), `bots_weapon` (weapons by number, for those who may carry them), `bots_goal` (a name from the map, `x y z`, or `anywhere`; empty for the match
itself), `bots_peace 1` (nobody shoots) and `bots_report` (1 tells what they do, 2 follows every jump).

## Building

- Browser: `emcmake cmake -S . -B build-web -GNinja -DCMAKE_BUILD_TYPE=Release`, then
  `cmake --build build-web --target etl`. It makes `etjs.js` and `etjs.wasm`. Emscripten 7.0.5.
  `etjs.js` is a module: `import` gives a function that takes the page's settings and hooks (`Module`) and starts the game.
- Server: as upstream's, with `-DBUILD_CLIENT=OFF`. Keep `-DBUILD_CLIENT_MOD=ON`: the pack needs the client's libraries
  for the check of `sv_pure`.
- On GitHub: `.github/workflows/engine.yml` builds the server for Linux x64, macOS and Windows x64, one pack with every
  system's client libraries, and the browser client, all from one commit. A tag `engine-<yyyy-mm-dd>` publishes them.
  Started by hand it also plays: `.github/live-server.ts` fetches the game's files, runs a server with bots on each system,
  changes the map and stops it.
