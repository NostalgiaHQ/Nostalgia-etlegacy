#!/bin/sh
# Our servers run upstream's code: every change in what the server is built from must be for the browser only, inside
# #ifdef __EMSCRIPTEN__. Prints what is not. Needs unifdef and upstream's tag. misc/server-check.sh [tag]
tag=${1:-v2.86.2}
cd "$(dirname "$0")/.." || exit 2
a=$(mktemp) b=$(mktemp) bad=0
# Without the browser's parts, comments and empty lines. The two rewritten lines are the same test with one more case.
plain() { unifdef -U__EMSCRIPTEN__ | sed -e 's|//.*||' -e 's/defined(__EMSCRIPTEN__) || //' -e 's/^#if  *_WIN32/#ifdef _WIN32/' | grep -v '^[[:space:]]*$'; }
for f in $(git diff --name-only "$tag" -- src/qcommon src/botlib src/server src/game src/sys src/splines src/tvgame); do
	case $f in src/sys/etjs_*) continue ;; esac
	git show "$tag:$f" | plain > "$a"
	plain < "$f" > "$b"
	diff "$a" "$b" > /dev/null || { bad=1; echo "== $f"; diff "$a" "$b" | head -20; }
done
[ $bad = 0 ] && echo "the server's code is upstream's"
exit $bad
