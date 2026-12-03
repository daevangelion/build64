#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Campaign scenes (M6): every map as a play scene from the whole-campaign
# pack on the host and, with --ares, on ares at 4 MiB; summary table and
# contact sheets under the evidence directory. Options and verdicts:
# test/run/campaign.py --help.
#
#   test/run/campaign.sh [--ares] [--maps LIST] [--split N | --pack FILE] [--ticks N]
# Env: BUILD_DIR (default $B64_WORK/builds/campaign), TMPDIR,
#      B64_EVIDENCE (default $B64_WORK/evidence/m6/CampaignScenes).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/campaign}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
mkdir -p "$TMPDIR"
cd "$ROOT"
exec python3 test/run/campaign.py "$@"
