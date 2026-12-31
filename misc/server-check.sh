#!/bin/sh
# Our servers run upstream's code: every change in what the server is built from must be for the browser only, inside
# #ifdef __EMSCRIPTEN__. The only other changes allowed are upstream's own later fixes, kept as they made them in
# misc/upstream (<commit>-<file>.patch, each for one file). The same goes for the client's game code in src/cgame.
# Prints what is neither. Needs unifdef and upstream's tag. misc/server-check.sh [tag]
tag=${1:-v2.86.2}
cd "$(dirname "$0")/.." || exit 2
a=$(mktemp) b=$(mktemp) old=$(mktemp) bad=0
# Without the browser's parts, comments and empty lines. The two rewritten lines are the same test with one more case.
plain() { unifdef -U__EMSCRIPTEN__ | sed -e 's|//.*||' -e 's/defined(__EMSCRIPTEN__) || //' -e 's/^#if  *_WIN32/#ifdef _WIN32/' | grep -v '^[[:space:]]*$'; }
for f in $(git diff --name-only "$tag" -- src/qcommon src/botlib src/server src/game src/sys src/splines src/tvgame src/cgame); do
	case $f in src/sys/etjs_*) continue ;; esac
	git show "$tag:$f" > "$old"
	for fix in $(grep -lxF "+++ b/$f" misc/upstream/*.patch); do
		patch -s "$old" "$fix" || { bad=1; echo "== $fix does not fit $tag"; }
	done
	plain < "$old" > "$a"
	plain < "$f" > "$b"
	diff "$a" "$b" > /dev/null || { bad=1; echo "== $f"; diff "$a" "$b" | head -20; }
done
[ $bad = 0 ] && echo "the code is upstream's, with fixes from $(ls misc/upstream | cut -d- -f1 | sort -u | wc -l | tr -d ' ') of their later commits"
exit $bad
