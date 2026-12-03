# Oracle (dirty side)

The oracle is NBlood (commit `497385d6`) built for the host inside the
vault (`~/.build64-dirty/oracle/`), with exporters added by the patch in
`test/oracle/patches/` (GPL-2.0-only). Only dirty agents work here. Entry
to the vault is `podman unshare <cmd>`; the scripts below do it themselves.
Everything in this directory except `patches/` is MIT and contains no
third-party code.

It runs headless (SDL dummy video and audio, no window, no sound device),
never reads the wall clock, and advances the simulation only by ticks:
the classic 8-bit software renderer for pictures, the game's own level
loader, the engine in its Blood 1.21 behaviour.

Outputs go to `$B64_WORK/fixtures/` and contain numbers and pictures
only (docs/architecture.md section 9.4). **Their layouts are specified in
`docs/specs/oracle-fixtures.md`**; that document, not this directory, is
what the clean and game sides read.

| Kind | Path | Content |
|---|---|---|
| manifests | `fixtures/manifest/<set>.json` | oracle commit, patch hashes, settings, data file hashes, per capture the input hash and every file's size and hash, per trace the sprite peaks |
| inputs | `fixtures/input/<name>.txt` | the input script a run was made from |
| snapshots | `fixtures/snap/<map>/<run>-t<tick>.snap` | sector, wall, sprite tables, lists, globals at a tick |
| API calls | `fixtures/api/<function>/<map>-<run>-t<tick>.probe` | 20,000 recorded calls per function against that snapshot |
| state traces | `fixtures/trace/<map>/<run>.trace` | per-tick player, sprites, moving sectors and walls, generator state, hash |
| pictures | `fixtures/pic/<map>/<pose>-<W>x<H>.png`, `poses.txt`, `palette-*.rgb` | posed cameras, no HUD or weapon, 320x200 and 640x480 |
| long runs | `fixtures/trace/<map>/play-s<n>.hashes`, `.k300` | per-tick record hashes and complete records every 300 ticks of a play session (pool 2048) |
| campaign | `fixtures/input/camp-<map>.txt`, `fixtures/trace/<map>/camp.hashes`, `camp.k300`, `fixtures/pic/campaign/` | one 3,000-tick session and one start picture for each of the 68 maps |
| multiplayer | `fixtures/mp/<session>/input-p<n>.txt`, `mp.hashes`, `mp.k300`, `mp.mplog` | 35 sessions of 2-4 players (co-op, BloodBath, teams), 3,000 ticks, deaths, frags and table use per tick |

## Use

```
test/oracle/run.sh build            # export 497385d6 from the vault clone, apply patches, build (35 s)
test/oracle/run.sh list             # capture sets
test/oracle/run.sh all              # capture every set into $B64_WORK/fixtures (25 s)
test/oracle/run.sh e1m1             # one set
test/oracle/run.sh verify           # two fresh captures per set, every file hash compared
test/oracle/run.sh check            # re-read every fixture from the manifests; negative control
```

Long play sessions for sizing tables (`play.py`, about 3 minutes each step):

```
test/oracle/run.sh play gen         # make inputs/play-<map>-s<n>.txt with the oracle's autopilot
test/oracle/run.sh play run         # replay at pools 2048, 4096 (+1536 for session 1);
                                    # peaks and comparison -> fixtures/manifest/play-<map>.json;
                                    # per-tick hashes and key records of the 2048 run -> fixtures/trace/<map>/
test/oracle/run.sh play verify      # fresh 2048 replays must reproduce those files byte for byte
test/oracle/run.sh campaign gen     # one autopilot session per map -> inputs/camp-<map>.txt (7 min)
test/oracle/run.sh campaign run     # replay all, start pictures -> fixtures, manifest/campaign.json (5 min)
test/oracle/run.sh campaign verify  # a second full run must be byte-identical
test/oracle/run.sh mp run           # 35 multiplayer sessions -> fixtures/mp, manifest/mp.json
test/oracle/run.sh mp verify        # a second full run must be byte-identical
```

Scratch goes to `$B64_WORK/tmp/oracle` (`B64_ORACLE_TMP`) and is
removed after each capture. `B64_FIXTURES` redirects the output tree.

## Files

| File | Role |
|---|---|
| `oracle.env` | pinned commit, vault paths, the one build line |
| `build.sh` | builds the oracle in the vault from a fresh export plus `patches/*.patch`; installs `run-job.sh` and `USAGE.txt` there |
| `patches/0001-oracle-exporters.patch` | the exporters: a job interpreter and six small hooks (clock and frame presentation off, sprite pool, start-up, posed camera) |
| `patches/0002-oracle-frames-multiplayer.patch` | game frames as drawn (`frame`), game messages (`msglog`), key flags as a 13th input column, multiplayer sessions (`players`, `netopts`, `inputp`, `autopilotmp`, `mplog`, per-player trace fields) |
| `patches/0003-oracle-full-tables.patch` | sessions built to fill the tables: `give` for every player, `apmode 1` (close in with explosives), the first full sprite pool / extension-record table recorded (`FULL.txt`, event log) |
| `mkpatch.sh` | regenerates the last patch from an edited copy of the vault tree (the earlier patches are its base) |
| `run-job.sh` | runs one job file headless (installed into the vault; other dirty agents use it from there) |
| `USAGE.txt` | job-file and input-script reference, installed into the vault for other dirty agents |
| `capture.py` | capture sets -> job files -> oracle -> export through fixed layouts and key allowlists -> manifest; `verify` |
| `b64fix.py` | readers for the fixture files (used by `capture.py`, `check.py`, `mapview.py`) |
| `check.py` | re-reads the fixture tree: sizes, hashes, snapshot structure, every trace hash, PNGs; one flipped byte must be caught |
| `mapview.py` | top-down plot of a snapshot with a trace's path, for choosing poses and routes (output is game-derived: keep it under `$B64_WORK`) |
| `route.py` | closed-loop route builder used to make the E1M1 input scripts |
| `play.py` | long autopilot sessions: input generation, replays at several sprite pools, peaks |
| `campaign.py` | one autopilot session and one start picture for every map the INI and the add-on name |
| `mp.py` | multiplayer sessions in one oracle process: autopilot for every player, two replays, per-tick event log |
| `inputs/*.txt` | input scripts of the E1M1 traces and of the play sessions |
| `poses/*.txt` | camera poses per map (`name x y z ang horiz sect [tick]`; a tick column takes the picture after that many idle ticks) |

Other dirty agents who need their own measurements copy the built tree
(`podman unshare cp -a ~/.build64-dirty/oracle/nblood ~/.build64-dirty/notes/<Name>/`)
and never edit `~/.build64-dirty/oracle/`; see `USAGE.txt` there.

## Settings the port mirrors (architecture D14)

Recorded in every manifest: modern extensions compiled out
(`NOONE_EXTENSIONS=0`); vanilla switch off; sprite pool 2048 (decision D16; job option
`spritepool` and `B64_SPRITE_POOL=4096` for the 1.21 size, independent of
the vanilla switch); `totalclock` pinned to
the tick clock (4 x ticks done; the engine timer is frozen and the driver
sets the clock before every tick and every capture); single player,
skill 2; sound off; cut scenes skipped.

Simulation generators: `wrand` (the game's) and `krand` (`randomseed`)
are in every trace record and snapshot. The game's view-only generator is
not simulation state and is not exported.

Fixed-point replacements of floating point that change a simulation
result (D14) are to be listed here by the game side. None recorded yet.

## How a capture is made

`capture.py` writes one job file per run and passes it to `run-job.sh`
through `podman unshare`. A job is a list of commands (`map`, `input`,
`run <n>`, `snapshot`, `probe`, `trace`/`endtrace`, `pic`; full list in
`USAGE.txt`). The oracle writes raw files into scratch; `capture.py`
parses each one completely, checks it (snapshot lists, trace hashes,
probe counts, picture not flat), copies the binary files whose layout is
fixed by the exporter, converts frames to indexed PNG, and writes text
records and the manifest from allowlisted integer keys only. Pictures are
rendered in their own run: drawing writes light-effect shades into the
world tables, while probes and snapshots leave a trace byte-identical.

Routes were built closed-loop (run, read the trace, adjust) and frozen as
input scripts; E1M1 starts inside a grave whose lid slides open, so every
run begins with 120 idle ticks and a sideways jump.

## Adding a capture

Add a pose file or an input script, add an entry to `SETS` in
`capture.py`, run `run.sh <set>`, then `run.sh verify <set>` and
`run.sh check`. A new exported quantity needs: the exporter (vault tree,
then `mkpatch.sh`, `build.sh`), the reader in `b64fix.py`, the allowlist
in `capture.py`, and its layout in `docs/specs/oracle-fixtures.md`.
