#!/bin/sh
# The browser's client has cgame and ui linked in, where a desktop loads each as a library of its own. Both hold functions
# and variables the engine has too, under the same names. This writes web/names_cgame.h and web/names_ui.h, which give
# every one of a module's names a prefix, so that each keeps its own. Run it when a build stops at "duplicate symbol"
# (after taking in a new version of ET: Legacy), then build again. Names that begin with Web_ stay as they are: they are
# how the engine and the modules call each other (web/hud.h, web/size_*.c).
#   misc/web-names.sh /path/to/build-web /path/to/llvm-nm
[ -x "$2" ] || { sed -n 's/^#   /Usage: /p' "$0"; exit 2; }
cd "$(dirname "$0")/.." || exit 2
for module in cgame ui; do
	lib=$(find "$1" -name "$module.mp.wasm.*.a" | head -1)
	[ -n "$lib" ] || { echo "no $module library in $1: build the target $module first"; exit 1; }
	{
		echo "// Written by misc/web-names.sh. The names $module has for itself, apart from the engine's."
		"$2" --defined-only "$lib" 2> /dev/null | awk '$2 ~ /^[TDBRVWC]$/ { print $3 }' | sed "s/^${module}__//" | grep -v '^Web_' \
			| LC_ALL=C sort -u | awk -v m="$module" '{ print "#define " $1 " " m "__" $1 }'
	} > "web/names_$module.h"
	echo "$module: $(grep -c define "web/names_$module.h") names"
done
