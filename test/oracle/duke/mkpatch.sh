#!/bin/sh
# SPDX-License-Identifier: MIT
# Regenerate one patch in test/oracle/patches/duke/ (default: the last) from an
# edited oracle tree in the vault (dirty side only): the difference between a
# fresh export of the pinned commit (with its submodules and every patch before
# the named one) and the edited tree, for the files listed. The patch's header
# text (everything before its first `--- ` line) is kept; a new patch gets the
# standard header. Edit a private build (USAGE.txt: B64_DUKE_VAULT_DIR), then:
#   MKPATCH_FILES="src/oracle_audio.c ..." test/oracle/duke/mkpatch.sh <edited tree> [<patch name>]
# A layer that only adds its own src/oracle_<x>.c lists just that file.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PATCHES=$(cd "${B64_DUKE_PATCHES:-$HERE/../patches/duke}" && pwd)
. "$HERE/duke.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 B64_DUKE_PATCHES="$PATCHES" ${MKPATCH_FILES:+MKPATCH_FILES="$MKPATCH_FILES"} \
    sh "$HERE/mkpatch.sh" "$@"
fi
SRC=$HOME/$ORACLE_VAULT_SRC
TREE=$1
FILES=${MKPATCH_FILES:-"src/oracle.c src/game.c src/menues.c Makefile jfbuild/src/sdlayer2.c jfbuild/src/engine.c"}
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
  printf 'SPDX-License-Identifier: GPL-2.0-only\n\nbuild64 behaviour-oracle exporters for JFDuke3D %s\n(submodules: %s).\nApplied in the vault by test/oracle/duke/build.sh (patch -p1), in name order.\nThe added lines are build64'"'"'s own work under GPL-2.0-only; the context lines\nare jfduke3d'"'"'s (GPL-2.0, see its GPL.TXT) and JFBuild'"'"'s (BUILDLIC.TXT).\n\n' \
    "$ORACLE_COMMIT" "$ORACLE_SUBMODULES" > "$HEAD"
fi
{
  cat "$HEAD"
  for f in $FILES; do
    if [ -e "$BASE/$f" ]; then
      diff -u --label "a/$f" --label "b/$f" "$BASE/$f" "$TREE/$f" || [ $? = 1 ]
    else
      diff -u --label /dev/null --label "b/$f" /dev/null "$TREE/$f" || [ $? = 1 ]
    fi
  done
} > "$LAST.new"
mv "$LAST.new" "$LAST"
echo "wrote $LAST ($(wc -c < "$LAST") bytes)"
