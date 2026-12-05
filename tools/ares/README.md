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

## Harness speed (2026-12-03)

`test/run/ares.sh` runs ares with `Video/Driver=None`: the harness's
pictures are copied from RDRAM by the test harness device and the guest log
is the emulator's output, so nothing needs presenting. Before, every frame
was presented through OpenGL 3.2 on Mesa's llvmpipe in the private Xvfb
(`ARES_VIDEO=gl` restores that; it stays the default with `ARES_DRIVER`,
whose commands take pictures of the X screen). The RDP is paraLLEl-RDP on
the GPU either way.

Measured on the build host (12 cores, load average 20-41 from other work), E6M9
campaign scene (`campaign.py` routes, oracle session), two variants side by
side through the slots, each pair twice with the start order swapped; CPU =
the ares process's user + system seconds:

| scene | `gl` wall s | `none` wall s | `gl` CPU s (threads) | `none` CPU s (threads) |
|---|---|---|---|---|
| 600 ticks | 142.5, 153.7 | 131.3, 148.8 | 151-153 (43) | 111-112 (18) |
| 3,000 ticks, `--timing --full-cart` | 254.5, 285.4 | 246.6, 269.9 | 259.4, 260.5 (43) | 195.2, 194.6 (18) |

`none` saves 3-8 % of the wall time of one run and about 25 % of its CPU
(llvmpipe's 25 threads per emulator), which the other slots get back.
Pictures (sha256 of the run's `ares-test-*.ppm`: 600 `0201b14199bdf9f8`,
3,000 `65e5c3c06d6736f9`) and the guest log less paraLLEl-RDP's `[WARN]`
GPU memory-budget lines (their count varies from run to run within one
variant) are byte-identical in every run (600 `7fdc7307b3e5a78a`, 3,000
`c9308b391b5c0a06`).

GPU presentation was measured too (VirtualGL 3.1.5 unpacked outside the
tree, `VGL_DISPLAY=egl` on the GTX 1060, `LD_PRELOAD` of its GLX faker,
same Xvfb): 600 ticks 396.4 and 404.2 s against `gl` 212.0 and 214.5 s in
the same pairs, 348-403 CPU s; its per-frame read-back and copy into the X
server cost more than llvmpipe. Not kept.

Lane cost: the same 600-tick E6M9 scene with `B64_ARES_HW=1`
(interpreter, `ForceInterpreter=true`) against the default recompiler, side by
side, both `none`, the two start orders: 418.9 and 347.1 s against 137.9
and 135.5 s (2.6-3.0 times, 210-280 s more per check), 335-348 against
111-112 CPU s. Pictures equal the recompiler's; the guest log's emulated
timings differ (both caches are emulated).

Load gate (`ARES_LOAD_MAX`, default 2 x cores, 24 on a 12-core host; `ARES_LOAD_SPACING`,
default 20 s): with another slot in use, a new emulator waits while the 1-minute
load average is at least the limit or the previous start was under the
spacing ago, without holding a slot; an emulator alone starts at once. The
wait is logged on stderr (`ares: load gate: ...`) and its seconds written to
`gate.txt`.
The default was cores - 1 in 294e7e0; the build host's background load from other
projects (20-41) then held three of the four slots, and a 600-tick campaign
smoke would have run at one job (about 1.5-2 h). At 2 x cores the gate
only stops a run piling onto a badly overloaded host.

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
| `$B64_WORK/evidence/m6/GamePerf/gp-e4m5.route` (E4M5, oracle session, 450 ticks, shipping profile; `ai_cult`, `ai_garg`, `ai_spid`, `ai_small` loaded) | tick 450 `5b000a81c54fac32` then, same picture; now (m8-savelate, the game's free-slot hash, host scene with the campaign pack) `4bc62b04567ffbe8`, equal to `make blood-camp`'s E4M5 tick 450 | 56 s / 22 s |
| `game/blood/test/e1m1-complete.route` (`TRACE_PACK_ARGS=--sound`) | 4,440 ticks, last `563d6a287e0a04f7` (`b5cdda5fde6061bb` before the game's free-slot hash, m8-savelate) | 2,193 s / 971 s |

The main ROM of the E4M5 scene faults in the lane as the boot scene does, at
the `init` unit's first call (`EPC C3F0000C`).
With `B64_ARES_HW_LIKE=fetch,icache` the fixed boot scene passes too (state
and checked picture equal; the raw picture, which carries emulated timings,
differs).

# SC64 model and real hardware (2026-12-04, m8-link-hw)

The shared ares' SC64 model (`ares/n64/cartridge/sc64.cpp`) hid two
differences that broke the online link on the M64 + SC64 (`docs/design/net.md` 3.6):
commands complete at once (real: 70-190 us, `CMD_BUSY` set meanwhile), and
`m` leaves no read DMA running (real: `u` bit 31 set after `m` for every
frame). Its buffer also answers CPU word accesses only (PI DMA reads open
bus), so `plat/n64/net.c` probes at open and keeps a word path for ares;
the SC64 takes PI DMA. ares was not patched.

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
