#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Adapted from MIT tr64 b61661c tools/ares/build-remote.sh.
#
# Build the hardware-likeness ares (tools/ares/README.md) outside the
# repository: the files of the shared patched ares ($HOME/hl64-ares/src, revision
# below, plus that checkout's uncommitted modifications, saved as
# patches/local-tree.patch), then hw-likeness.patch (or ARES_PATCH.patch:
# ARES_PATCH=trace builds the cache-trace ares of tools/layout; a path names a
# patch kept elsewhere, as tools/video/capture.patch).
#
#   tools/ares/build-hw.sh [output-dir]   (default $B64_WORK/ares-hw)
#   ARES_PATCH=trace tools/ares/build-hw.sh $B64_WORK/ares-trace
#   ARES_PATCH=tools/video/capture.patch tools/ares/build-hw.sh $B64_WORK/ares-video
#
# output-dir gets src/, patches/, build/desktop-ui/ares and manifest.txt with
# every hash (test/run/ares.sh gives every run private settings). Re-made from
# scratch each time; the shared $HOME/hl64-ares is only read. Same CMake options
# as $HOME/hl64-ares/build.
# Env: ARES_SRC (default $HOME/hl64-ares/src), ARES_JOBS (default 4).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REV=d9117003192cd43806ddc24d20c764ddb9afc965
SRC="${ARES_SRC:-$HOME/hl64-ares/src}"
OUT="${1:-${B64_WORK:-$HOME/work/build64}/ares-hw}"
JOBS="${ARES_JOBS:-4}"
PATCH="${ARES_PATCH:-hw-likeness}"
FILE="$HERE/$PATCH.patch"
if [[ $PATCH == */* ]]; then FILE=$PATCH; PATCH="$(basename "$PATCH" .patch)"; fi
[[ -f "$FILE" ]] || { echo "build-hw: no $FILE" >&2; exit 1; }
[[ "$(git -C "$SRC" rev-parse HEAD)" == "$REV" ]] || { echo "build-hw: $SRC is not at $REV" >&2; exit 1; }
[[ -z "$(git -C "$SRC" ls-files --others --exclude-standard)" ]] || { echo "build-hw: $SRC has untracked files" >&2; exit 1; }
rm -rf "$OUT/src" "$OUT/build" "$OUT/patches"
mkdir -p "$OUT/src" "$OUT/patches"
git -C "$SRC" archive "$REV" | tar -x -C "$OUT/src"
git -C "$SRC" diff "$REV" >"$OUT/patches/local-tree.patch"
cp "$FILE" "$OUT/patches/$PATCH.patch"
for p in local-tree "$PATCH"; do
 patch -p1 -d "$OUT/src" --forward --no-backup-if-mismatch -s <"$OUT/patches/$p.patch" \
  || { echo "build-hw: $p.patch does not apply on $REV" >&2; exit 1; }
done
cmake -S "$OUT/src" -B "$OUT/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DARES_CORES=n64 \
 -DARES_BUILD_LOCAL=ON >"$OUT/cmake.log" 2>&1 || { echo "build-hw: cmake failed, $OUT/cmake.log" >&2; exit 1; }
ninja -C "$OUT/build" -j "$JOBS" >"$OUT/ninja.log" 2>&1 || { echo "build-hw: ninja failed, $OUT/ninja.log" >&2; exit 1; }
{ echo "revision $REV"
  (cd "$OUT" && sha256sum patches/*.patch build/desktop-ui/ares)
  echo "build: cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DARES_CORES=n64 -DARES_BUILD_LOCAL=ON; ninja -j $JOBS"
  c++ --version | sed -n 1p; } >"$OUT/manifest.txt"
cat "$OUT/manifest.txt"
