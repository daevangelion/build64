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
