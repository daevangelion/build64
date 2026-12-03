#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the behaviour oracle inside the vault (dirty side only):
# a fresh export of the pinned commit of the pristine clone, plus
# test/oracle/patches/*.patch, built in ~/.build64-dirty/oracle/nblood.
# The pristine clone is never modified. Usage: test/oracle/build.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/oracle.env"
if [ "${B64_IN_VAULT:-0}" != 1 ]; then
  exec podman unshare env B64_IN_VAULT=1 sh "$HERE/build.sh" "$@"
fi

SRC=$HOME/$ORACLE_VAULT_SRC
O=$HOME/$ORACLE_VAULT_DIR
git -C "$SRC" cat-file -e "$ORACLE_COMMIT^{commit}" || { echo "build.sh: $ORACLE_COMMIT is not in the vault clone" >&2; exit 1; }
mkdir -p "$O"
rm -rf "$O/nblood.new"
mkdir "$O/nblood.new"
git -C "$SRC" archive "$ORACLE_COMMIT" | tar -x -C "$O/nblood.new"
for p in "$HERE"/patches/*.patch; do
  patch -s -p1 -d "$O/nblood.new" < "$p"
done
# shellcheck disable=SC2086
if ! make -C "$O/nblood.new" -j"$(nproc)" blood $ORACLE_MAKE_FLAGS > "$O/build.log" 2>&1; then
  echo "build.sh: build failed; log (inside the vault): $O/build.log" >&2
  grep -n "error" "$O/build.log" | head -n 20 >&2
  exit 1
fi
test -x "$O/nblood.new/nblood"
rm -rf "$O/nblood"
mv "$O/nblood.new" "$O/nblood"
cp "$HERE/run-job.sh" "$HERE/USAGE.txt" "$O/"
{
  echo "project $ORACLE_PROJECT"
  echo "commit $ORACLE_COMMIT"
  for p in "$HERE"/patches/*.patch; do echo "patch $(basename "$p") $(sha256sum < "$p" | cut -d' ' -f1)"; done
  echo "flags $ORACLE_MAKE_FLAGS"
  echo "compiler $(g++ -dumpfullversion)"
} > "$O/BUILD.txt"
echo "oracle built: $(sha256sum < "$O/nblood/nblood" | cut -d' ' -f1)"
