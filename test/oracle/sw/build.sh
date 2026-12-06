#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the Shadow Warrior behaviour oracle inside the vault (dirty side only):
# a fresh export of the pinned jfsw commit and its three submodules from the
# pristine clone, plus test/oracle/patches/sw/*.patch, built in
# ~/.build64-dirty/oracle-sw/jfsw. The pristine clone is never modified.
# Usage: test/oracle/sw/build.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PATCHES=$(cd "$HERE/../patches/sw" && pwd)
. "$HERE/sw.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 sh "$HERE/build.sh" "$@"
fi

SRC=$HOME/$ORACLE_VAULT_SRC
O=$HOME/$ORACLE_VAULT_DIR
git -C "$SRC" cat-file -e "$ORACLE_COMMIT^{commit}" || { echo "build.sh: $ORACLE_COMMIT is not in the vault clone" >&2; exit 1; }
mkdir -p "$O"
rm -rf "$O/jfsw.new"
mkdir "$O/jfsw.new"
git -C "$SRC" archive "$ORACLE_COMMIT" | tar -x -C "$O/jfsw.new"
for s in $ORACLE_SUBMODULES; do
  path=${s%%:*}
  commit=${s#*:}
  [ "$(git -C "$SRC" ls-tree "$ORACLE_COMMIT" "$path" | awk '{print $3}')" = "$commit" ] \
    || { echo "build.sh: submodule $path is not at $commit in $ORACLE_COMMIT" >&2; exit 1; }
  mkdir -p "$O/jfsw.new/$path"
  git -C "$SRC/$path" archive "$commit" | tar -x -C "$O/jfsw.new/$path"
done
for p in "$PATCHES"/*.patch; do
  [ -e "$p" ] || continue
  patch -s -p1 -d "$O/jfsw.new" < "$p"
done
# shellcheck disable=SC2086
if ! make -C "$O/jfsw.new" -j"$(nproc)" sw $ORACLE_MAKE_FLAGS CFLAGS="$ORACLE_CFLAGS" CXXFLAGS="$ORACLE_CFLAGS" > "$O/build.log" 2>&1; then
  echo "build.sh: build failed; log (inside the vault): $O/build.log" >&2
  grep -n "error" "$O/build.log" | head -n 20 >&2
  exit 1
fi
test -x "$O/jfsw.new/sw"
rm -rf "$O/jfsw"
mv "$O/jfsw.new" "$O/jfsw"
cp "$HERE/run-job.sh" "$HERE/USAGE.txt" "$O/"
{
  echo "project $ORACLE_PROJECT"
  echo "commit $ORACLE_COMMIT"
  for s in $ORACLE_SUBMODULES; do echo "submodule ${s%%:*} ${s#*:}"; done
  for p in "$PATCHES"/*.patch; do [ -e "$p" ] && echo "patch $(basename "$p") $(sha256sum < "$p" | cut -d' ' -f1)"; done
  echo "flags $ORACLE_MAKE_FLAGS"
  echo "cflags $ORACLE_CFLAGS"
  echo "compiler $(gcc -dumpfullversion)"
} > "$O/BUILD.txt"
echo "oracle built: $(sha256sum < "$O/jfsw/sw" | cut -d' ' -f1)"
