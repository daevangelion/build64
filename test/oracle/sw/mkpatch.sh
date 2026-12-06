#!/bin/sh
# SPDX-License-Identifier: MIT
# Regenerate the LAST patch in test/oracle/patches/sw/ from an edited oracle
# tree in the vault (dirty side only): the difference between a fresh export of
# the pinned commit (with its submodules and all earlier patches) and the edited
# tree, for the files the exporters touch. The last patch's header text
# (everything before its first `--- ` line) is kept; a missing last patch gets
# the standard header. Edit a copy of ~/.build64-dirty/oracle-sw/jfsw (for
# example ~/.build64-dirty/notes/<Name>/jfsw), then run:
#   test/oracle/sw/mkpatch.sh <edited tree> [<patch name>]
# MKPATCH_FILES replaces the list of files compared (a patch touching other files,
# e.g. 0020's sound probes: see its header).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PATCHES=$(cd "$HERE/../patches/sw" && pwd)
. "$HERE/sw.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 sh "$HERE/mkpatch.sh" "$@"
fi
SRC=$HOME/$ORACLE_VAULT_SRC
TREE=$1
FILES=${MKPATCH_FILES:-"src/oracle.c src/oracle.h src/game.c Makefile jfbuild/src/sdlayer2.c jfbuild/src/engine.c"}
LAST=${2:-$(ls "$PATCHES"/*.patch 2>/dev/null | tail -n 1)}
[ -n "$LAST" ] || { echo "mkpatch.sh: no patch to regenerate; name one" >&2; exit 1; }
case $LAST in /*) ;; *) LAST=$PATCHES/$LAST ;; esac
BASE=$(mktemp -d)
HEAD=$(mktemp)
trap 'rm -rf "$BASE" "$HEAD"' EXIT
git -C "$SRC" archive "$ORACLE_COMMIT" | tar -x -C "$BASE"
for s in $ORACLE_SUBMODULES; do
  mkdir -p "$BASE/${s%%:*}"
  git -C "$SRC/${s%%:*}" archive "${s#*:}" | tar -x -C "$BASE/${s%%:*}"
done
for p in "$PATCHES"/*.patch; do
  [ -e "$p" ] || continue
  [ "$p" = "$LAST" ] && break
  patch -s -p1 -d "$BASE" < "$p"
done
if [ -e "$LAST" ]; then
  sed -n '/^--- /q;p' "$LAST" > "$HEAD"
else
  cat > "$HEAD" <<EOF
SPDX-License-Identifier: GPL-2.0-only

build64 behaviour-oracle exporters for JFShadowWarrior $ORACLE_COMMIT
(submodules: $ORACLE_SUBMODULES).
Adds a headless job interpreter (src/oracle.c) and the hooks it needs.
Applied in the vault by test/oracle/sw/build.sh (patch -p1). The added files
are build64's own work under GPL-2.0-only; the context lines are jfsw's
(GPL-2.0, see its GPL.TXT) and JFBuild's (BUILDLIC.TXT).

EOF
fi
{
  cat "$HEAD"
  for f in $FILES; do
    if [ -e "$BASE/$f" ]; then
      diff -u --label "a/$f" --label "b/$f" "$BASE/$f" "$TREE/$f" || [ $? = 1 ]
    else
      diff -U0 --label /dev/null --label "b/$f" /dev/null "$TREE/$f" || [ $? = 1 ]
    fi
  done
} > "$LAST.new"
mv "$LAST.new" "$LAST"
echo "wrote $LAST ($(wc -c < "$LAST") bytes)"
