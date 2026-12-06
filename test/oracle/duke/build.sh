#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the Duke Nukem 3D behaviour oracle inside the vault (dirty side only):
# a fresh export of the pinned jfduke3d commit and its three submodules from the
# pristine clone, plus test/oracle/patches/duke/*.patch in name order, built in
# ~/.build64-dirty/oracle-duke/jfduke3d. The pristine clone is never modified.
# Usage: test/oracle/duke/build.sh
#   B64_DUKE_VAULT_DIR  build elsewhere in the vault (path below $HOME), e.g.
#                       .build64-dirty/notes/<Name>/oracle-duke: a private build
#                       that never touches the shared one
#   B64_DUKE_PATCHES    take the patches from this directory instead
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PATCHES=$(cd "${B64_DUKE_PATCHES:-$HERE/../patches/duke}" && pwd)
. "$HERE/duke.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 B64_DUKE_PATCHES="$PATCHES" \
    ${B64_DUKE_VAULT_DIR:+B64_DUKE_VAULT_DIR="$B64_DUKE_VAULT_DIR"} sh "$HERE/build.sh" "$@"
fi

SRC=$HOME/$ORACLE_VAULT_SRC
O=$HOME/${B64_DUKE_VAULT_DIR:-$ORACLE_VAULT_DIR}
git -C "$SRC" cat-file -e "$ORACLE_COMMIT^{commit}" || { echo "build.sh: $ORACLE_COMMIT is not in the vault clone" >&2; exit 1; }
mkdir -p "$O"
rm -rf "$O/jfduke3d.new"
mkdir "$O/jfduke3d.new"
git -C "$SRC" archive "$ORACLE_COMMIT" | tar -x -C "$O/jfduke3d.new"
for s in $ORACLE_SUBMODULES; do
  path=${s%%:*}
  commit=${s#*:}
  [ "$(git -C "$SRC" ls-tree "$ORACLE_COMMIT" "$path" | awk '{print $3}')" = "$commit" ] \
    || { echo "build.sh: submodule $path is not at $commit in $ORACLE_COMMIT" >&2; exit 1; }
  mkdir -p "$O/jfduke3d.new/$path"
  git -C "$SRC/$path" archive "$commit" | tar -x -C "$O/jfduke3d.new/$path"
done
for p in "$PATCHES"/*.patch; do
  [ -e "$p" ] || continue
  patch -s -p1 -d "$O/jfduke3d.new" < "$p"
done
# shellcheck disable=SC2086
if ! make -C "$O/jfduke3d.new" -j"$(nproc)" duke3d $ORACLE_MAKE_FLAGS CFLAGS="$ORACLE_CFLAGS" CXXFLAGS="$ORACLE_CFLAGS" > "$O/build.log" 2>&1; then
  echo "build.sh: build failed; log (inside the vault): $O/build.log" >&2
  grep -n "error" "$O/build.log" | head -n 20 >&2
  exit 1
fi
test -x "$O/jfduke3d.new/duke3d"
rm -rf "$O/jfduke3d"
mv "$O/jfduke3d.new" "$O/jfduke3d"
cp "$HERE/run-job.sh" "$HERE/USAGE.txt" "$O/"
{
  echo "project $ORACLE_PROJECT"
  echo "commit $ORACLE_COMMIT"
  for s in $ORACLE_SUBMODULES; do echo "submodule ${s%%:*} ${s#*:}"; done
  for p in "$PATCHES"/*.patch; do [ -e "$p" ] && echo "patch $(basename "$p") $(sha256sum < "$p" | cut -d' ' -f1)"; done
  echo "flags $ORACLE_MAKE_FLAGS"
  echo "cflags $ORACLE_CFLAGS"
  echo "compiler $(gcc -dumpfullversion)"
  echo "binary $(sha256sum < "$O/jfduke3d/duke3d" | cut -d' ' -f1)"
} > "$O/BUILD.txt"
echo "oracle built: $(sha256sum < "$O/jfduke3d/duke3d" | cut -d' ' -f1)"
