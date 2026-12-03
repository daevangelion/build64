#!/bin/sh
# SPDX-License-Identifier: MIT
# Regenerate the LAST patch in test/oracle/patches/ from an edited oracle tree in
# the vault (dirty side only): the difference between a fresh export of the
# pinned commit with all earlier patches applied and the edited tree, for the
# files the exporters touch. The last patch's header text (everything before its
# first `--- ` line) is kept. Edit a copy of ~/.build64-dirty/oracle/nblood,
# then run: test/oracle/mkpatch.sh [<edited tree>]
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/oracle.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 sh "$HERE/mkpatch.sh" "$@"
fi
SRC=$HOME/$ORACLE_VAULT_SRC
TREE=${1:-$HOME/$ORACLE_VAULT_DIR/nblood}
FILES="source/blood/src/oracle.cpp source/blood/src/oracle.h GNUmakefile source/build/src/timer.cpp source/build/src/sdlayer.cpp source/blood/src/blood.cpp source/blood/src/db.cpp source/blood/src/levels.cpp source/blood/src/eventq.cpp source/blood/src/view.cpp"
LAST=$(ls "$HERE"/patches/*.patch | tail -n 1)
BASE=$(mktemp -d)
HEAD=$(mktemp)
trap 'rm -rf "$BASE" "$HEAD"' EXIT
git -C "$SRC" archive "$ORACLE_COMMIT" | tar -x -C "$BASE"
for p in "$HERE"/patches/*.patch; do
  [ "$p" = "$LAST" ] && break
  patch -s -p1 -d "$BASE" < "$p"
done
sed -n '/^--- /q;p' "$LAST" > "$HEAD"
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
