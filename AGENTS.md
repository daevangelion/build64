# Agent rules

Read `docs/PROVENANCE.md` and the sections of `docs/architecture.md` your
brief names before anything else. Your brief names your side (dirty, clean
or game); you keep it for your whole life.

- Absolute paths. `$B64_WORK` is the work root (default `~/work/build64`):
  data, scratch, worktrees, locks, fixtures and evidence live there, never
  in the repository.
- Sources you may and may not use: `docs/PROVENANCE.md` sections 2 to 5.
  Clean and game agents never open, search for or download the forbidden
  projects of section 3 and never run `podman unshare`. If you see such
  material by accident, stop reading and report it to Main.
- Read contracts as committed (`git show main:<path>` or your own worktree
  after merging main). An uncommitted file in the main working tree is
  somebody's draft.
- Game data: `$B64_WORK/data/blood/` and `$B64_WORK/data/sw/` (Shadow
  Warrior Complete: `SW.GRP`, `WT.GRP` Wanton Destruction, `dragon/` Twin
  Dragon, `music/`), read-only. Never copy it into the repository or into a
  commit.
- Scratch only under `$B64_WORK/{builds,tmp}/<your name>`,
  with `TMPDIR` there. Delete your scratch when you finish. Never write
  build output inside the repository. Cold storage outside `$B64_WORK` is
  for bulk copies only (no builds, no worktrees).
- Another agent's scratch is not an input: never point a run at files under
  someone else's `builds/` or `tmp/` directory (they delete it when they
  finish). Copy what you need into your own scratch first, or build it.
- `$B64_WORK/locks/` holds the ares slot locks. Never delete
  it or anything in it. Never start ares by hand; use `test/run/ares.sh`.
- Parallel slices work in `git worktree`s under
  `$B64_WORK/wt/<slice>` on branch `<milestone>-<slice>`.
  Only the integrator merges to `main`.
- Shared files (`Makefile`, `include/b64/*.h`, `engine/core/eng.*`,
  `engine/mem/*`) have one owner named in the brief. Ask the owner
  (`write agent://<name>`); do not edit them.
- C99. No C++, no floating point in `game/` or in engine code the
  simulation calls, no `malloc` after boot.
- Commits: author and committer `daevangelion
  <150335908+daevangelion@users.noreply.github.com>`; `git commit -- <own
  paths>`; never `git add -A`; no rebase, reset, stash or push; `make
  provcheck` passes first.
- Commit to your own branch when a piece builds and its checks pass; no
  review request is needed for that. Main arranges one independent review
  per slice on working code and merges to `main`. Ask Main for a review
  before committing only when you change behaviour in the allocator, the
  loader, paging/code units, or the harness's verdict logic.
- Long jobs (campaigns, anneals, ares sets, oracle sweeps): start them with
  the bash tool's `async: true`, `timeout: 0` and a `notify` regex on the
  line that marks completion or failure, then end your turn; the result
  wakes you. Never poll: no `sleep`, `until` loops, `nohup` detaching,
  repeated `tail`/`pgrep` checks, or `wait` calls just to look at progress.
  Do other work while it runs.
- The `hot.ld` anneal changes speed only, never behaviour or hashes, so it
  never blocks a merge: integrators gate with the current layout and land
  the annealed layout afterwards as its own commit, checked by the size
  gate, `codefit`, the CP03 and BB1 4-view timing scenes and one campaign
  map.
- One front end for every game (user, 2026-12-06): the same screens, the
  same options and the same behaviour in `engine/ui` for Blood and Shadow
  Warrior; a game's look (fonts, pictures, strings, sounds) comes only from
  its pack's UI section. No per-game menus, option sets or screen code, and
  no feature shipped half done: a front-end feature is generic, finished and
  data-driven, or it is not merged. Compiling an unused generic feature out
  of a game's build to save its image bytes is allowed; changing what a
  screen does per game is not.
- How to run things (do not explore the harness or the emulator's source;
  these are the only entry points):
  - one scene on the host: `test/run/scene.py --host [--checks F.py]
    test/scenes/NAME.route`
  - the same scene on ares at 4 MiB: `test/run/scene.py --ares [--checks
    F.py] [-j N] test/scenes/NAME.route` (it builds the ROM, takes an ares
    slot through `test/run/ares.sh` and waits at the load gate; never start
    ares any other way)
  - the campaign: `test/run/campaign.py [--ares] [--cart blood|pp-cp]
    [--maps a,b] [--ticks N]` (integrators only, once per delivery)
  - the VI's own output (what a TV shows, not the frame buffer):
    `test/run/vi-shots.sh ROM OUTPUT-DIR COUNT`
  - a ROM: `python3 tools/build.py` (`docs/BUILDING.md` 4)
- Run budget (user, 2026-12-06): prove a change with the fewest runs that
  show it works and that one negative control fails; host first, then the
  ares scenes your change touches, at most 2 ares slots per agent. No
  whole-campaign, all-map or long sweeps unless your brief names them. The
  machine is shared: an ares run waits at the load gate behind everyone's.
- Verification follows `docs/architecture.md` section 9: host tests and
  affected scenes only; cart scenes on ares at 4 MiB through the harness.
  No whole-map or whole-campaign runs unless your brief makes you the
  integrator.
- Integrators: the ROM delivery smoke is the 600-tick campaign, all 68
  maps, host = cart, 4 cart jobs in parallel when the ares slots are free,
  plus one play check per cart. Full 3,000-tick timed runs
  (`campaign.py --full-cart --timing`, hours) are only for performance
  records and comparisons, when the brief asks for them; they never hold
  up a delivery (user, 2026-12-03).
- Every cart build (shipping, test, online, every cart) shows the QR crash
  record on its fatal screen, and every delivered ROM's ELF is archived so
  `tools/fatal/decode.py` resolves the QR to function and line (user
  requirement, first stated for tr64 2026-11-18; applied here 2026-12-04).
  A ROM without it is not delivered.
- Clean agents never read Main's transcript (`history://Main`, Main's
  `sessions://` entries): Main works on the dirty side. Ask Main instead.
- Never run a milestone gate set on ares (`test/run/m*.sh --ares`) as a
  regression check: run the cart scenes your change affects. Gate sets are
  run by Main when a milestone is recorded.
- If a document is missing, unclear or contradicted by a measurement,
  write to Main (`write agent://Main`) and continue with other work. A
  measurement overrides a document; do not silently change either.
- Never weaken a budget, a limit or a gate threshold to pass. Report the
  measured number.
- Working code over ceremony: build the thing, run it, report what you
  observed. Do not write plans, frameworks or tests of wiring.
- Prefix shell commands with `rtk`.
- Final report: status by brief item, commit ids, the exact commands you
  ran with their observed results, and what you did not verify.
