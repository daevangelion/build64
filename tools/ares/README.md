# Hardware-likeness ares lane

From MIT tr64 b61661c (`tools/ares/README.md`, `hw-likeness.patch`). tr64's
first run on hardware (an M64, a MiSTer-derived FPGA console with a
SummerCart64) died at the first code-unit call although ares ran the same
ROM: with Status.KX set, that core does not translate an instruction fetch
whose address has bits 63:60 >= 8 (every sign-extended kseg2 PC) and fetches
`PC & 0x1FFFFFFF` uncached instead (tr64 `docs/hw/m64-tlb.md`). Resident text
at `0xC0001000` survives by alias (the wired entry maps `0xC0000000 + x` to
physical `x`); a unit at `0xC1000000` runs the RAM-less region at physical
`0x01000000` and faults at `EPC C3F0000C`, BadVAddr `FFFFC0C0`.

`hw-likeness.patch` adds two switches to ares, read at power-on from
`ARES_HW_LIKE` (comma list); unset, ares is unchanged:

- `fetch`: in 64-bit kernel mode a PC in a mapped segment with bits 63:60 >= 8
  is fetched at `PC & 0x1FFFFFFF`, uncached, ignoring the TLB.
- `icache`: `CACHE Hit_Invalidate_I` clears the line at the translated
  address's index without a tag compare (read from the core's source, not
  confirmed by any measurement: opt-in).

Nothing else of the core is modelled (no instruction micro-TLB, no PI timing,
no fill-rate cost).

## Build (outside the repository)

```
rtk tools/ares/build-hw.sh            # $B64_WORK/ares-hw
```

The files of the shared ares (`$HOME/hl64-ares/src` at
`d9117003192cd43806ddc24d20c764ddb9afc965` plus that checkout's uncommitted
modifications, saved as `patches/local-tree.patch`), then
`hw-likeness.patch`; CMake Release, `ARES_CORES=n64`, `ARES_BUILD_LOCAL=ON`,
`ninja -j 4`; `manifest.txt` has every hash. Built 2026-11-19 (GCC 16.2.1,
192 s): `hw-likeness.patch` (as applied, with this tree's header)
`430e8295...`, `local-tree.patch` `cfe62aa9...`, binary `3e4d446d...`.

## Run

`B64_ARES_HW=1` in the environment of `test/run/ares.sh` (so of `scene.sh
--ares`, `trace.sh --ares`, `campaign.sh --ares`, `controls.py --cart`)
selects that binary (default `ARES_BINARY`), the interpreter
(`General/ForceInterpreter=true`, so both caches are emulated) and
`ARES_HW_LIKE=${B64_ARES_HW_LIKE:-fetch}`. The slot locks, private Xvfb and
settings are the same as for every run. The interpreter is slower than the
recompiler in wall time; emulated frame times are not comparable between the
two lanes.

## Measured (2026-11-19)

Boot scene, test profile (`B64_TEST=1`), Expansion Pak off:

| ROM | stock ares | lane, `fetch` |
|---|---|---|
| main 4b7baf7, SDK 0822b98aa06b (KX/SX/UX set) | state `b84a49c7` | `EXCEPTION 2 EPC C3F0000C: Read from invalid memory address`, BadVAddr `FFFFC0C0`, SR `241094E3`, R02 `C1000000` (the `init` unit's entry): tr64's hardware record |
| SDK dde6197a28aa (32-bit kernel mode) | `scene PASS`, state `b84a49c7` | `scene PASS`, same state and picture |

On the fixed build the cart controls (unloaded unit, pool, allocation after
boot, write above 4 MiB, missing loader) fail for their stated reasons in
both lanes; the unloaded unit's call takes the 32-bit TLB refill vector and
reports `code unit test not loaded` with SR `24109403` (no KX/SX/UX).

Fixed build, host = cart in both lanes, the same hashes as the host:

| scene | result | lane wall / stock wall |
|---|---|---|
| `test/scenes/trace-test-e1m1.route` (test game; closures `{a, b}` then `{b, c}`, `b` called through a resident pointer) | 600 ticks, last `9ec006c94d7710a2` | 68 s / 19 s |
| `$B64_WORK/evidence/m6/GamePerf/gp-e4m5.route` (E4M5, oracle session, 450 ticks, shipping profile; `ai_cult`, `ai_garg`, `ai_spid`, `ai_small` loaded) | tick 450 `5b000a81c54fac32`, same picture | 56 s / 22 s |
| `game/blood/test/e1m1-complete.route` (`TRACE_PACK_ARGS=--sound`) | 4,440 ticks, last `b5cdda5fde6061bb` | 2,193 s / 971 s |

The main ROM of the E4M5 scene faults in the lane as the boot scene does, at
the `init` unit's first call (`EPC C3F0000C`).
With `B64_ARES_HW_LIKE=fetch,icache` the fixed boot scene passes too (state
and checked picture equal; the raw picture, which carries emulated timings,
differs).

# Cache-trace ares

`trace.patch` (the RenderPerf/M1Frame diagnostic ares, made a patch for
`tools/layout`): I-line, D-fill and data-access traces of chosen frames and
the no-miss-penalty switches. Built the same way, into its own directory:

```
ARES_PATCH=trace rtk tools/ares/build-hw.sh $B64_WORK/ares-trace
```

Run through `test/run/ares.sh` with `ARES_BINARY` set to it (the
recompiler). Variables and file formats: `tools/layout/README.md`. Built
2026-11-20 (GCC 16.2.1, 164 s): `trace.patch` as applied `8dd09739...`,
`local-tree.patch` `cfe62aa9...`, binary `9b0e0b66...`.
