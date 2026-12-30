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
`misc/server-check.sh` fails when one is not. The port also has a few small changes in the client's code (`src/client`,
`src/cgame`, `src/ui`) outside such guards. We build the client for the browser only, so a desktop client
built from here has not been tried.

| Where | Change |
|---|---|
| `cmake/ETLEmscripten.cmake`, `web/` | The browser build, with the few libraries it needs. `cgame` and `ui` are linked in, so a client plays only on servers built from the same commit. |
| `web/gl_fixed.c`, `web/include/GL/glew.h` | The desktop OpenGL the classic renderer uses, made of WebGL 2: matrices, two textures at once, alpha test, fog, a clip plane, vertex arrays, and its shader programs translated. **The renderer itself (`src/renderer`, `src/renderercommon`) is upstream's, unchanged**: mend the drawing here, not there. |
| `src/sdl/sdl_glimp.c` | In the browser the renderer's own program does the brightness, so `r_gamma` works at once. |
| `src/qcommon/files.c`, `src/client/cl_main.c` | A server with `sv_pure` asks which pack the client's game code comes from. The built-in code names the pack on the server's list that holds the game's libraries. |
| `src/qcommon/common.c` | In the browser the page's clock paces the game, memory is smaller, and the page may start the game with up to 96 commands. A server takes 32, as upstream's: give it a settings file. |
| `cmake/ETLSetupFeatures.cmake` | `-DWEB_CJSON=ON` builds a server with the browser client's copy of cJSON. |

## Building

- Browser: `emcmake cmake -S . -B build-web -GNinja -DCMAKE_BUILD_TYPE=Release`, then
  `cmake --build build-web --target etl`. It makes `etjs.js` and `etjs.wasm`. Emscripten 7.0.5.
- Server: as upstream's, with `-DBUILD_CLIENT=OFF`. Keep `-DBUILD_CLIENT_MOD=ON`: the pack needs the client's libraries
  for the check of `sv_pure`.
