#!/bin/sh
# The browser port this fork started from holds an aimbot, a wallhack and faster "Arcade" rules. None of it may come in.
# Looks in the source, and in the built files named as arguments (full paths): misc/clean-check.sh [/path/etjs.wasm ...]
export LC_ALL=C # plain bytes: many times faster than the locale's own matching
words='rshook|icebot|ethook|aimbot|aimpoint|eth32|etjs_target|aimworld|addyaw|addpitch|multikill|doublejump|etjs_arcade'
cd "$(dirname "$0")/.." || exit 2
found=$(grep -rniE "$words" src cmake etmain web bots CMakeLists.txt)
# The server's sv_wallhack.c is upstream's protection against wallhacks, so that word is looked for in the client only.
found="$found$(grep -rni wallhack src/client src/cgame src/ui src/renderer src/renderercommon src/sdl web)"
for file; do
	[ -r "$file" ] || { echo "cannot read $file" >&2; exit 2; }
	found="$found$(strings - "$file" | grep -iE "$words" | sed "s|^|$file: |")"
done
[ -z "$found" ] && { echo "clean"; exit 0; }
echo "$found" | head -40
exit 1
