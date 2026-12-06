# Native format: sound effects (SFXT, SFXB) and the mixer

Status: revision 2 (SndPerf, 2026-11-19: 11,025 Hz output, 22,050 Hz
samples stored at half rate, event-driven read planning; revision 1 Audio,
2026-11-18). Clean side. Reader: `engine/snd/snd.c`;
writer: `tools/cook/n64_snd.py` (codec in `tools/cook/n64_adpcm.c`). Source
format: `src-sound.md`. Music: `n64-music.md`. Measured numbers come from
the cook's reports, host runs and ares runs at 4 MiB through
`test/run/m4.sh`; evidence under `$B64_WORK/evidence/m4/Audio/`.

All words big endian. Sections are 16-byte aligned and padded to 16
(architecture 4.4). Pack ids: 5 SFXT (resident), 6 SFXB (streamed), 7 MUSD,
8 MUSB. `python3 -m tools.cook.n64_pack ... --sound` adds all four.

## 1. Decisions and their measurements

**Revision 2: output at 11,025 Hz** (D7/D17: sound need not match the
original sample for sample). Measured on ares at 4 MiB, same `m4-bench`
scene (8 voices of the 22,050 Hz class + music), audio CPU per 1/30 s of
output: revision 1 4.26 ms mixing (2.60 decode, 1.26 resample/add) plus
2.26 ms of read planning not counted then; revision 2 **1.89 ms in all**
(worst tick 2.73 ms, worst buffer 1.27 ms). In the e4m5 combat frame of
tick 302 (the audio's time inside that render frame, counted by an
instrumented build): 24 % before, 13 % after (section 8). What it costs in
sound: nothing above 5.5 kHz (2.1 % of the bench output's energy, 0.4 % of
the burst's, 0.1 % of the music's), no more zero-order-hold images of the
11,025 Hz effects; 22,050 Hz samples are low-passed in the cook, not
aliased. Cart: effects 15,561,312 -> 10,963,024 B (69.7 % of the row),
music 14,231,488 -> 12,069,440 B (`n64-music.md`).

**Codec B64A on the engine's CPU mixer**, not the SDK's VADPCM on its RSP
mixer. Same cost scene on ares at 4 MiB (`m4-bench`: eight effects of the
22,050 Hz class at once for 15 s plus one music stream), per 30 Hz tick:

| candidate | CPU mean / worst | RSP | audio pool | allocations after boot |
|---|---:|---:|---:|---:|
| (a) SDK mixer (`mixer_try_play`), VADPCM 4-bit from audioconv64, rings allocated at boot, rspq buffers in the GPU row | 3.37 / 4.98 ms | >= 1.46 ms (high-priority rounds waited for at once; lower bound) | 124,608 B in 14 boot allocations | 0 |
| (b) engine CPU mixer, B64A 4-bit | 4.26 / 5.49 ms (4.13 / 5.38 in the final gate run) | 0 | 86,224 B in 3 boot allocations | 0 |

(b) costs less in total (CPU + RSP; the RSP also sets up the renderer's
triangles), holds 38 KiB less of the audio row, and decodes identically on
host and cart (the host's WAV is the cart's output; the engine's decode and
mix were checked sample for sample against the cook's decoder). (a) as
measured is commit 181bc66 (`plat/n64/snd-rsp.c`), removed since.

**4-bit effects at source rates.** SNR / segmental SNR (dB) of the decode
against the source over 12 samples (6 loudest, 6 most sibilant), evidence
`quality/quality.txt` with source and decoded WAVs per sample:

| | 4-bit | 3-bit |
|---|---:|---:|
| B64A | 24.7 / 26.4 | 18.7 / 19.3 |
| VADPCM (audioconv64, dithered) | 23.1 / 23.3 | 15.8 / 16.6 |

Worst case `BLODSPT2` (35 % of samples at full scale): B64A 23.7 / 16.6 dB at
4 / 3 bits, VADPCM 15.6 / 5.8. 4-bit fits the row: **SFXT 31,728 B + SFXB
15,529,584 B = 15,561,312 B, 98.9 % of 15 MiB** (3-bit would be 12,111,456 B,
77.0 %).

## 2. Codec B64A

A frame is 16 mono samples: one header byte `filter << 4 | shift` (filter
0-4; shift 0-12 at 4 bits, 0-13 at 3 bits), then the 16 residuals packed
most significant bit first (4-bit: 8 bytes, frame 9 B; 3-bit: 6 bytes,
frame 7 B). Filters (k0, k1): (0,0) (60,0) (115,-52) (98,-55) (122,-60).
With r the signed residual and h1, h2 the two previous outputs (0 at the
first sample of a sample or track):

    x = ((r * 4096) >> shift) + ((h1*k0 + h2*k1 + 32) >> 6)    4-bit
    x = ((r * 8192) >> shift) + ((h1*k0 + h2*k1 + 32) >> 6)    3-bit
    x clamped to int16; h2 = h1; h1 = x

(`>>` arithmetic.) The encoder tries every (filter, shift) per frame with
the decoder in the loop and keeps the least squared error. Source PCM is
`(b - 128) << 8`. Size is that of 4-bit VADPCM without its 128-byte
codebook per sample.

## 3. SFXT (resident) and SFXB

SFXT header, 32 B: `"SFXT"`, version 2, codec 2, bits (4), effect count E,
sample count S, loop count L, resident bytes. Then:

- E effect entries, 16 B, ids strictly increasing, **every** SFX record of
  sounds.rff: u16 id, u16 sample (0xFFFF: dangling), u16 base rate (11,025
  or 22,050 from `format`), u16 relVol, u32 pitch (16.16, the record's), u16
  loop index (0xFFFF none), u16 0.
- S sample entries, 16 B: u32 offset in SFXB (multiple of 16), u32 0, u32
  stored samples, u8 rate shift (0 or 1), u8 0, u16 flags (bit 0 resident).
  A sample is stored at its records' rate >> shift: shift 1 when **every**
  record using it is a 22,050 Hz one (the cook low-passes it below 5.1 kHz,
  a 95-tap Kaiser-windowed sinc in integers, and keeps every second sample:
  ceil(n / 2) stored samples); shift 0 when any record plays it at 11,025
  Hz. A voice plays at entry rate x pitch >> shift.
- S u32 source bytes (the RAW length: `eng_snd_sample_bytes`), padded to 16.
- L loop entries, 32 B: u32 loop start (stored samples: the record's start
  >> shift), 12 B zero, i16 h1, i16 h2: the decoder history before the
  frame holding the loop start, 12 B zero. A loop replays from that frame
  and skips `start & 15` samples.

SFXB: each stored sample's frames from its offset, padded to 16. The engine
checks every entry at boot (offsets, spans inside SFXB, shift at most 1,
reserved zeros, ids ordered, loop starts inside their samples) and fails
naming the entry; it refuses version 1 tables.

Data rules (src-sound.md): the 14 dangling ids (23, 108, 109, 154, 204,
205, 264, 800, 801, 1301, 2202, 4023, 4024, 7009) have entries with sample
0xFFFF: play returns -1 and counts `dangling`; `eng_snd_sample_bytes` is -1.
A RAW used by several ids is stored once; `3014` and `44`, played at 11,025
and 22,050 Hz, are one sample each with two entries (the rate belongs to
the entry; both keep shift 0). 941 entries, 787 samples (267 at shift 1),
28 loops. Unreferenced RAWs and the LOGO/GT WAVs are not stored.

### 3.1 SNDN: name-keyed samples (Shadow Warrior)

A game whose effect table is its own code (Shadow Warrior,
`docs/specs/sw-data.md` 5) gets, in place of SFXT (same id 5, same SFXB id
6), a directory of samples by file name. Writer: `n64_snd.named`
(`tools/cook/shadow/cart.py`); reader `engine/snd/init_snd.c` (boot checks:
header, names sorted and unique, each naming a sample, sample spans inside
SFXB, shift at most 1, a rate, reserved zeros; fatal naming the entry) and
`engine/snd/snd.c` (`eng_snd_sample`: binary search of the names, any
letter case; section 5.1). Nothing is resident: every sample streams.

Header, 32 B: `"SNDN"`, version 1, codec 2, bits (4), sample count S, name
count N, 8 B zero. Then:

- N name entries, 16 B, sorted by name: 12 B name (upper case 8.3 as
  stored, e.g. `40MMBNCE.VOC`, zero padded), u16 sample, u16 0. Twin
  Dragon's cart: its loose VOCs replace Shadow Warrior's same-named ones.
  The taunts (`docs/specs/sw-audio.md` 5) are entries 1..10 of `SW.RTS`
  (the same file for the three carts) under the names `RTS01`..`RTS10`:
  taunt n is `RTS` and n in two digits; no VOC file name (8.3 with `.VOC`)
  can be one of them.
- S sample entries, 16 B: u32 offset in SFXB (multiple of 16), u32 stored
  samples, u16 source rate (Hz, the VOC's), u8 rate shift, u8 0, u32 source
  samples. Shift 1 for a source above 16,537 Hz (1.5 x 11,025: the 22,050 Hz
  class, 21,739 and 22,222 Hz in the data), low-passed and halved as in
  section 3; every other sample keeps its rate (6,000 to 11,111 Hz). A voice
  plays at source rate x pitch >> shift.

Names whose files decode to the same samples at the same rate share one
sample. Padded to 16. Counts per cart: `sizing-sw.md`.

## 4. Streaming (architecture 4.4, D17)

Everything streams except a resident set. A stream reads its frames by
**pieces of 1008 bytes** (112 frames of 9 B, 144 of 7 B, a multiple of 16:
no piece splits a frame) into **four slots**: the piece playing and the
three after it (after the last piece, the loop's), every missing one asked
for at once, every stream's nearest missing piece before anyone's next one,
at most 6 audio reads in `engine/io`'s queue (it holds 16; the tile cache
keeps up to 8). A slot whose read is in flight is never reused, nor one
holding data while a mix job is queued (section 6.1). Three ahead:
the output keeps playing while the frame loop is busy (section 6), so the
lookahead (at least 3 x 1,008 B: 488 ms of a sample stored at 11,025 Hz,
244 ms of one kept at 22,050) covers a slow tick; with one read in flight
and three slots, the 39.6 ms ticks of gameplay starved nothing but the 128
ms-state-hash ticks of play scenes did.

Planning is event-driven: a stream's reads are looked at only when it
starts, loops, reaches the first frame of its next piece, or had a read
refused, and the pump does that work at most every 2 ms and only while a
read is in flight (it polls just those, at most 6) or something is to plan.
Planning all nine streams four times every 2 ms, as revision 1 did, cost
120-150 us a time with the interrupts off: 6 % of a render frame.

Reads go through `engine/io` at the head of its queue
(`b64_io_submit_first`). Audio's allowance is **8 KiB per 1/30 s of
output** (rate / 30 frames): a credit that grows with the output played, not per
tick, because streams consume by time and a tick can last several 1/30 s;
it holds at most three allowances (24 KiB), and `engine/io` still bounds
every frame to 32 KiB (the tile cache takes at most 24 KiB of it). A cut
allowance below one piece still accrues to one piece (the starved controls
read, slowly). A voice starts when its first piece is in; a stream whose
next frame has not arrived after it started is an **underrun** (counted per
mix; the voice holds its place). The report gives each read's time from
submit to seen done (`read_us_mean/max`).

Resident rule (cook): samples whose ids are played by QAV or SEQ frames
(weapons, actor animations: the most frequent), encoded <= 4,032 B, by
number of referencing resources then size, up to 40 KiB. On this data that
is **3 samples, 5,088 B** (only 10 sound ids are referenced by QAV/SEQ
frames); they are stored first in SFXB and read at boot.

## 5. Voices, rules, 3D

8 voices (`B64_SND_VOICES`), plus the music stream. The voice rule: a free
voice if any; otherwise the voice of lowest priority is taken if its
priority is not above the new sound's (ties: the oldest), else the new
sound is refused (`refused`). Priority = loudness (the larger channel gain)
+ 65,536 for every non-ambient voice. Ambient voices go first.

3D (`ENG_SND_3D`): the original's rule, src-sound.md section 3: with dx, dy
shifted right by 4 and dz by 8, r = isqrt(dx^2+dy^2+dz^2), d = max(64,
(r>>2)+(r>>3)), volume = relVol*80/d; non-3D volume = relVol*80; both
clamped to 255. Pan: the source direction against the listener's right
(Build angle + 512), Q14; the far channel keeps at least 30 % (gain *
(1 - 0.7 * |pan|)). Gains are Q12 (volume * 16 * master / 255).
`ENG_SND_RAWVOL` (the game's ambient generators, which compute the final
volume themselves): the volume is that 0..255 value, centred, with no relVol
scaling and no attenuation; `eng_snd_set_volume` keeps the scale. Loops: the
record's loopStart, only with an owner (the original's rule);
`ENG_SND_LOOPALL` loops the whole sample from 0 whatever the record says
(owner required); ambient sources loop from 0 when their record has no loop.

Ambient sources (`eng_snd_ambient`): up to 32; per tick, full volume within
`near`, linear to 0 at `far` (Build units, z scaled by 1/16); an audible
source without a voice starts one, an inaudible one gives its voice back.

### 5.1 Shadow Warrior's voices (SNDN; `docs/specs/sw-audio.md` 8.2)

The game computes distance, pan, pitch and priority itself
(`include/b64/snd.h` `eng_snd_voice_*`). A play names an SNDN sample, left
and right levels 0..255 (gains Q12: level x 16 x effects volume / 255; 255
is a full-scale sample at -6 dB, as Blood's loudest), a pitch as a 16.16
multiplier of the source rate (rate = source rate x pitch >> (16 + shift),
step capped below 6), the game's priority 0..255 and loop (the whole
sample from 0, history 0). The voice rule is section 5's with the game's
priority in place of loudness: a free voice; else the lowest priority
(oldest of equals) if not above the new one, taken (`stolen`); else refused.
A handle is serial x 8 + voice, so it names one play: once the voice ended,
was stopped or taken, levels, pitch and stop ignore it and "still playing"
answers 0. Levels and pitch change from the next mixed frame; a pitch change
keeps the position (the step changes, the fraction stays). With SNDN the
effect-id calls find no effect (`eng_snd_play` -1, counted `unknown`).

## 6. Mixer and output

Output **11,025 Hz** stereo in AI buffers of 224 frames (20.3 ms; revision 1
mixed at 22,050 Hz, section 1). Rates are computed against the nominal
11,025 Hz (the DAC runs at 11,023: 0.02 % pitch), so every stored effect
and the music play at the exact step 1, a 22,050 Hz sample kept at its rate
(the two-rate samples) at step 2, and pitched sounds at any step below 6.
Per mix and stream: decode every source sample the buffer needs into one
run, whole frames at a time as far as the piece holding them goes
(decoded samples not yet reached wait in the stream), then one resampling
loop (nearest sample; steps 1 and 2 have their own loops, step 1 unrolled)
multiplies by the gain and adds into a centre bank and, for a panned voice
in the same pass, the right-minus-left bank. A voice whose gains are both
0 is decoded and advanced but not added. Output = bank >> 13 (-6 dB per
full-scale voice), clamped; clipped frames are counted (the 16-effect
burst of full-volume records clips: 412 frames on the host).

**Feeding the AI (cart, `plat/n64/snd.c`).** The frame loop mixes ahead into
a ring of two premixed buffers (`b64_snd_pump`, interrupts on: from the idle
wait and from the renderer's collect and submit loops, beside their
`b64_io_pump`). The renderer calls it hundreds of times a frame and evicts
its code between calls, so the pump looks at the ring at most once a
millisecond (the early return is two cache lines of code) and plans reads
as section 4 says. The AI
interrupt (the SDK's buffer callback) hands the AI the oldest premixed
buffer, an 896-byte copy. If the frame loop has fallen behind by the ring
plus the AI's two buffers (about 80 ms: a map load, the state hash of a
play scene) the interrupt mixes the buffer itself, so the output never
stops. The frame loop's changes to the voices happen with interrupts off
(`sys_snd_lock`). It mixes with interrupts on while a premixed buffer is
waiting (the next interrupt takes that one); with the ring empty it is late
and the next interrupt may need the buffer it is mixing, so it mixes that
one with interrupts off, as the interrupt would. Buffers mixed with
interrupts off are counted (`late`, `late_ticking` after the first tick):
for up to 3 ms they hold off the VI's vblank handler (ares prints "VI
WARNING ... outside of vblank period"; the picture may change a field
late). An interrupt that finds the frame loop mixing with nothing waiting
would play silence and count an underrun (`collisions`; none measured).
Output latency, mix to DAC: at most four buffers, 896
frames (81 ms). Output underruns are read from the AI status busy bit
(bit 30) when the AI asks for a buffer: an idle AI while the engine runs is
a gap. If interrupts were off longer than the AI's queue, the pump (within
a millisecond) restarts the AI (`restarts`, also an underrun).

Why: the first cart output mixed only in the frame loop's idle wait into
three AI buffers (61 ms). Play scenes on ares then underran on almost every
tick (`m4-play` with the hash on every tick: 449 in 450 ticks;
`m5-straight`: 531 in 576): their ticks last 130-170 ms, the state hash of
every tick alone 128 ms (measured: game tick 3.6 ms, draw 10.5 ms). Without
the hash a gameplay tick lasts 35-40 ms, close to what a full three-buffer
queue holds: 10 underruns in 450 ticks. Now: 0 in both (section 8).

### 6.1 The mixer on the RSP (`B64_SND_RSP`, AudioRsp, 2026-12-02)

Architecture D5, reopened: the decode and the mix move to RSP microcode;
the CPU keeps the voice work. Build flag `B64_SND_RSP` (plat/n64/module.mk):
0 the CPU mixer (the host always), 1 the RSP mixer (the cart's default
since merge set 15, user 2026-12-02), 2 the RSP
mixer with every buffer also mixed on the CPU and compared (snd-rsp-check:
line), 3 = 2 with one predictor coefficient of the microcode off by one
step (the comparison's negative control).

**Plan and execute.** `b64_snd_mix` is two halves (engine/snd/snd_sys.h).
The planner does everything above that is not a sample: voice rule, gains,
positions, loops, read planning, starvation and the counters; per stream it
writes *ops*: an op names the stream's decoder state (history and the
samples held between ops, `b64_snd_dec_t`, in RDRAM), its *segments* (runs
of frames in one piece or resident sample: address, frames, samples kept,
the in-frame skip of a loop start, the history a start or loop sets), and
the frames to mix (count, out, position and step 16.16, left and right
gain). An op decodes at most 384 samples with the held ones, 8 segments;
a stream that needs more takes several ops. Ops reproduce one run over the
buffer exactly: positions stay frac + c x step and the decoded samples are
the same sequence. Executors: C (`exec_op`, the arithmetic of section 6;
`b64_snd_mix` plans and executes at once) and the RSP (`plat/n64/rsp_snd.S`,
one rspq command per AI buffer: job address, frames, output, done word).

**The RSP executor** (4-bit B64A only; the cook writes 4). Per op: DMA the
op and, on the stream's first op, its state; the held samples start the
run; per segment DMA its frames (any alignment) and decode them; mix; keep
the samples from `used` in the state; DMA it back on the stream's last
op. Decode carries the recurrence in lane 0: VMULF and three VMACF put
2 h1 (k0 << 8) twice and 2 h2 (k1 << 8) twice on top of VMULF's 0x8000,
i.e. 1024 (h1 k0 + h2 k1 + 32), whose bits 47..16 are the C prediction
(h1 k0 + h2 k1 + 32) >> 6; VMADH adds the residual at bit 16 and clamps
to 16 bits as the C clamp. A frame's residuals are two vectors from one
LPV (high nibbles by mask, low ones by VMUDN x 16 and mask, then VMUDM by
2^(16 - shift) unless shift is 0), taken one element at a time. Mix: four
arrays of 16-bit halves hold a 32-bit left and right sum per frame (any
op offset: LQV/LRV, SQV/SRV); each group of 8 frames restores the sums in
the accumulator (VMUDH high, VMADN low), adds sample x gain (VMADM; gains
are below 2^15), reads them back (VSAR); step 1 loads 8 consecutive
samples, other steps gather the nearest sample of each frame on the scalar
unit; lanes past the op's count are zeroed (VLT, VMRG). Output: sum x 8
restored and VMADH's clamp of bits 47..16 = clamp16(sum >> 13), which is
the C mixer's left (centre >> 13) and right ((centre + difference) >> 13 =
sum of sample x right gain >> 13). IMEM 2,240 B with rspq's own code; DMEM
704 B of data (rspq's part included) and 3,376 B of buffers (sums 1,920,
run 896, segment input 224, op 160, state 80, the rest 96), 16 B spare.

**Output path (cart).** The frame loop plans each premixed buffer, writes
the job back from the D-cache, invalidates the buffer and queues the
command as an rspq high-priority sequence, so it runs at the next command
boundary instead of behind the frame's graphics (two overlay switches,
about 9 us each, RspBench); the RSP DMAs the job's sequence number to an
uncached `done` word after the samples. The AI interrupt waits for that
word (bounded at 200 ms, kicking a halted RSP as plat/n64/gpu.c does)
before its copy. A frame loop that finds the ring empty (late) plans the
next buffer with interrupts off and queues it the same way. Buffers the
AI interrupt mixes itself (the ring empty during a long tick) are mixed on
the CPU by the C executor: the states are in RDRAM and both executors are
bit-exact, so either may mix the next buffer. The microcode
is a ROM file (`rsp_snd.b64rsp`, after the pack, found through the ROM's
table of contents) loaded into the audio pool at boot, so it takes no
resident image.

**Slots and queued jobs.** A job names its segments by their addresses in
the streams' slots, and the RSP reads them when it runs the job, after the
CPU planned it (at the next command boundary: at 640x400 the RSP has about
twice the graphics work). Once the plan has moved a stream past a piece,
section 4's planning no longer wants that piece's slot; a read into it that
lands before the job runs puts a stretch of a later piece where the job
decodes the end of the old one (the effects' "pitch wobble" the user heard
on the M64 at 640x400, HiRes4, 2026-12-05). So no slot holding data is
read over while a job is queued and not executed
(`sys_snd_planned != *sys_snd_done`, snd_sys.h; where every buffer is
mixed at once the two are the same word): the read waits for a later pump,
within the three-piece lookahead. Measurement builds (`B64_RCPPROF`)
count the reads put off (`pinned`). Host check, `B64_SND_HOLD=N`
(plat/host/snd.c): every N+1-th pump plans the buffers due and the N-th
pump after it executes them, `now` executes them as planned, `blind` keeps
`*sys_snd_done` equal to `sys_snd_planned` (an engine that cannot see the
queue). `m4.sh` requires the WAVs of burst, ambient, music, bench and play
held a pump (N = 1) to equal `now`'s and the blind control's to differ;
with the rule removed from `request` all five held WAVs differ from
`now`'s and every scene check still passes.

**Exactness.** Host: the planner and the C executor give WAV files byte
for byte equal to the earlier mixer on all seven `m4.sh` scenes (both
starve controls included). Cart, `B64_SND_RSP=2` (every RSP buffer mixed
again on the CPU from the same job and states): m4-bench 738 buffers,
e2m4 to tick 749 1,594, e6m9 to 2563 5,955, e4m5 to 592 1,432, cp05 to
1271 2,439, the play check (cart-blood-play, 3,800 ticks) 10,676: no sample
and no state differs (error energy 0). Negative control `B64_SND_RSP=3`
(filter 1's k0 off by one step) on m4-bench: 736 of 738 buffers differ,
320,024 samples, largest error 1,054. The game's state hash is the same
with either mixer on every route.

**Measured** (ares at 4 MiB, shipping builds, AudioRsp 2026-12-02;
evidence `$B64_WORK/evidence/m8/AudioRsp/`). Audio CPU per 1/30 s of
output (planning, the pump, buffers still mixed on the CPU), CPU mixer ->
RSP mixer: e2m4 1.86 -> 0.43 ms, e6m9 2.21 -> 0.45, e4m5 2.03 -> 0.41,
cp05 2.02 -> 0.42, play check 1.25 -> 0.88 (its state hash leaves 64 % of
the buffers to the interrupt, mixed on the CPU either way); audio in the
draw (PC profile, 10 ticks) 4.4 -> 0.8, 6.4 -> 1.1, 5.2 -> 0.85,
6.5 -> 0.9 ms. Underruns 0 (voices, music, AI) on all of them and on
`m4.sh --ares` with `B64_SND_RSP=1` (`B64_SND_RSP=2` itself starves the
play check's voices: 358). The interrupt waits for the RSP at most 565 us
(a late buffer queued just before it). RSP per
buffer of 224 frames, from the command to the done word: 655 us mean for
eight voices and the music on an idle RSP (m4-bench), 493-574 us mean in
the play routes (waiting for the running graphics command included), at
most 918 us; about 3 % of the RSP. Buffers the AI interrupt mixes (the
frame loop behind by the whole ring: ticks over about 60 ms, the play
scenes' state hash) stay on the CPU: 3-10 % of the buffers on these routes.

## 7. Memory (audio row, 128 KiB)

One boot arena plus the output's own buffers, nothing after boot:

| part | bytes |
|---|---:|
| SFXT | 31,728 |
| MUSD | 160 |
| resident samples | 5,088 |
| voice slots 8 x 4 x 1,008 | 32,256 |
| music slots 4 x 4,032 | 16,128 |
| mixer banks 2 x 256 x 4, decode run (384 samples, section 6.1) | 2,048 + 768 |
| decoder states 9 x 80 | 720 |
| **arena** | **88,896** |
| since D31 (MidiSynth): the slot records 9 x 4 x 40 moved here from the image's bss | +1,440 |
| carts with MIDI songs (`n64-midi.md`, `docs/design/midi.md` 3): the sequencer state, 16 voices, 16 decoder states; mix jobs 2 x 8,192 B instead of 2 x 4,096 | Blood shareware arena 68,592, pool peak 92,848 (ares) |
| cart: SDK AI buffers, two premix buffers, allocation headers | 4,832 |
| **audio pool peak, cart** | **93,728** of 131,072 (95,408 before section 6.1; revision 1: 101,936) |
| `B64_SND_RSP=1`: two jobs 2 x 4,096, the microcode 2,976 + 16 B header, the done word | +11,232: **104,960** |
| `B64_SND_RSP=2`: the check's state copies and output | +2,384: 107,344 |

## 8. Gate (`test/run/m4.sh [--ares]`)

Scenes drive the service through drivers linked with
`B64_SCENE_TEST_SOURCES=engine/snd/scene-NAME.c` (checks in
`test/run/m4-checks.py`):

| scene | what | checks |
|---|---|---|
| m4-burst | 16 effects of 1-3 s in one tick, then 4 distant ones | the rule's counts: plays 16, stolen 8, refused 4, ended 8; no underrun |
| m4-ambient | a looping ambient walked into and out of; an owner loop ended by `eng_snd_end_loop` | one start and one stop, loops taken, the tagged loop ends; no underrun |
| m4-music | track 9 near its end (seam), change to 3, same request again | starts 2, changes 1, loops 1; no underrun |
| m4-bench | 8 x 22,050 Hz effects + music, 15 s | cost per tick; no underrun |
| m4-play | gameplay: game/blood on e1m1 from scripted input (walk, turn, fire), 15 s, `hash every 0` (the state hash only on the last tick) | no stream, music or AI underrun |
| m4-starve | m4-bench with the read allowance cut to 256 B per 1/30 s | must fail its underrun checks (negative control) |
| m4-playstarve | m4-play with the allowance cut to 128 B per 1/30 s | must fail its underrun checks (negative control) |

Every scene: AI underruns 0 (cart), audio reads <= 24 KiB per tick, audio
pool peak within the row. Host runs write their output to WAV in the
evidence directory.

### 8.1 Shadow Warrior (`test/run/sw-snd.sh [--ares]`)

With a cooked SW cart pack (`tools.cook.shadow.cart --cart sw`), drivers
`engine/snd/scene-swvoices.c`, `scene-swmusic.c` and
`engine/cut/scene-swcut.c`; each fails on any deviation it sees:

| scene | what |
|---|---|
| sw-voices | names in any letter case, absent names, the taunts `RTS01`..`RTS10`; a 1-2 s sample left only; the same at pitch x2, panned; a short sample looped, its levels then its pitch changed while it plays, stopped; a taunt centred; the rule on 8 voices (equal priority takes the oldest, higher takes the lowest, lower refused), stale handles, the counts |
| sw-music | track 2 looped; the same request (keep); pause and resume; restart; track 14 once from 1 s before its end, then not playing; track 3; a missing track (stops, counted) |
| sw-cut | the B64V cutscene player (`include/b64/snd.h` `eng_cut_*`): the intro played whole with its three cues, the serpent's skipped by B, the sumo's not skipped by START, with its four cues; every frame decoded in the first tick whose clock reaches t_k; no frame late; pictures by CRC per tick |

The host's WAV of each scene is rebuilt by `test/run/sw-snd-wav.py` from
the voice and music events (`B64_SND_VOICELOG`) and the samples and tracks
decoded from the pack, and must equal it frame for frame (the mixer's
arithmetic: position sum of steps, sample x gain >> 13 per channel). On
ares the cutscene's per-tick picture CRCs must equal the host's.

Measured (SwEngAudio, 2026-12-06, SW cart pack of main d445657): host WAVs
equal to the model in all three scenes (176,400, 154,350 and 205,800
frames). Ares at 4 MiB: sw-voices passes with mix and decode 0.07 ms per
1/30 s of output (worst tick 0.16 ms), no underrun; sw-cut passes with the
137 per-tick pictures equal to the host's, no frame late, no AI underrun.
The cutscene's CPU cost per frame on the cart (worst): decode 9.5 ms (a
whole picture), palette conversion of 64,000 pixels 15.8 ms, the copy to
the display (`sys_present`) 5.9 ms; 115 audio buffers were mixed late by
the AI interrupt (none missed). The pacer dropped 2 of 560 ticks, both at
an animation's start (its palette, offsets and first frame are read
synchronously).

Measured on ares at 4 MiB (`m4.sh --ares`, branch m4-audio-fix): mixer and
decode per 1/30 s of output (mean) and per tick (worst); `late` = buffers
the AI interrupt had to mix (all of them during the map load, and 5 at the
last tick's state hash of m4-play):

| scene | mix + decode | tick | stream / AI underruns | late (ticking) | reads per tick, peak | read time mean / max |
|---|---:|---:|---:|---:|---:|---:|
| m4-burst | 0.75 / 3.17 ms | 33.3 ms | 0 / 0 | 2 (0) | 24,192 B | 1.9 / 2.8 ms |
| m4-ambient | 0.76 / 1.47 ms | 33.3 ms | 0 / 0 | 2 (0) | 6,048 B | 1.9 / 2.2 ms |
| m4-music | 0.64 / 0.94 ms | 33.3 ms | 0 / 0 | 2 (0) | 20,160 B | 2.3 / 6.3 ms |
| m4-bench | 4.20 / 5.47 ms | 33.3 ms | 0 / 0 | 2 (0) | 22,176 B | 1.9 / 6.8 ms |
| m4-play | 2.33 / 9.93 ms | 39.8 ms | 0 / 0 | 228 (6) | 18,464 B | 6.7 / 140.8 ms |
| m4-starve (control) | | | 114 effects: fails as required | | | |
| m4-playstarve (control) | | | 195 effects: fails as required | | | |

Outside the gate, `m5-straight` (the front end into E1M1, state hash on
every game tick, 157 ms ticks): as merged 531 AI underruns in 576 ticks;
now 0 AI, 0 stream and 0 music underruns, with 3,336 of 4,451 buffers mixed
late (the AI interrupt or the late frame loop) and 174 late VI handlers
(as merged: 0). Mix cost there 1.48 ms per 1/30 s of output.

The tile cache's stand-ins in m4-play are the same with and without the
sound sections (37 stand-in frames of 450), so audio's catch-up reads (up
to 24 KiB after a long tick, ahead of the tile reads in `engine/io`) did
not delay the tiles measurably there.

Start latency of an effect: the first piece's read (m4-play: at most 896
output frames, 41 ms) plus the output ring (at most 1,792 frames, 81 ms).
The VI reported its vblank handler late 8 times in m4-play: 2 during the map
load and 6 at the last tick's 128 ms state hash, none while the game ticked
(the output as merged: 0, and 449 underruns).
