# Videos of the cart at its own pace

A recording of a scripted cart scene in ares that plays at the console's
speed, however fast or slowly the host emulates it. ares under
`test/run/ares.sh` runs unthrottled (no audio driver paces it) at a speed
that depends on the lane and the host's load (Int8's pad smoke of 1cd9b2c:
2.29 wall seconds per emulated second on the title, 5.56 in the
hardware-likeness lane; the E1M1 run below: 155.2 s for 159.5 s), so a
screen grab of its window would not run at the game's pace. Instead the
emulator writes what the console outputs on the emulated clock, and the
pictures and the sound are put together at their emulated times.

- `capture.patch` (ares, built by `tools/ares/build-hw.sh`): with
  `ARES_CAPTURE_DIR` set, every VI field's picture (the framebuffer the VI
  reads, written once per change) and every AI DAC sample, each with its
  emulated time. Formats: the header of `ares/n64/vi/capture.cpp` in the
  patch. Nothing in the guest changes; the run goes through
  `test/run/ares.sh` (`ARES_BINARY`) like any other.
- `route.py`: the scene. The front end scripted from the title (START, NEW
  GAME, episode 1, the default skill), then a play route's pad events moved
  onto the new game's ticks, then the level-end screen held. It uses the
  route option `hash every N` of front-end scenes (`tools/routec/routec.py`):
  a scripted front-end scene otherwise logs the game's state hash on every
  game tick, about 140 ms each on the cart, and the game would run at about
  a sixth of its speed (the play check of 1cd9b2c: 30 ticks in 4.6 s).
- `assemble.py`: the MP4. One output frame per VI field (59.826 Hz NTSC), each
  showing the frame the game had presented, so every presented frame lasts
  exactly the fields it was on screen (the real-time loop presents fewer
  frames than ticks when frames are slow: that is what a player sees);
  320x240 scaled 3x nearest-neighbour, H.264; the AI's samples placed at their
  emulated time, AAC. `--start`/`--duration` cut a window (the highlight).

## Commands

Scratch under `$B64_WORK/{builds,tmp}/<name>`; nothing derived
from the game data goes into the repository (the generated route carries the
play route's input data).

```
# the capture ares (about 2 min with 4 jobs)
ARES_PATCH=tools/video/capture.patch rtk tools/ares/build-hw.sh $B64_WORK/ares-video

# the scene (E1M1 completion: the play route's events up to the exit switch;
# the level ends after game tick 4335)
python3 tools/video/route.py game/blood/test/e1m1-complete.route --last 4335 -o $T/video-e1m1.route
# the same with a state hash on every game tick, for the host check
python3 tools/video/route.py game/blood/test/e1m1-complete.route --last 4335 --hash-every none \
  --scene video-e1m1-hash -o $T/video-e1m1-hash.route

# host check: the front-end scene's game ticks equal the play route's trace
BUILD_DIR=$B/host-check B64_PACK=$PACK B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096 HOST_TIMEOUT=1200 \
  test/run/scene.sh --host -j 1 $T/video-e1m1-hash.route
# compare its `tick N HASH` lines with the play route's host trace (test/run/trace.sh)

# the ROM: the shipping ROM's commit, pack and ROUTE_PAD with the scene
make -j4 BUILD_DIR=$B/rom B64_PACK=$PACK B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096 SCENE=$T/video-e1m1.route rom

# the run (the harness ends it after the scene's ticks)
ARES_BINARY=$B64_WORK/ares-video/build/desktop-ui/ares ARES_CAPTURE_DIR=$O/cap \
  test/run/ares.sh $O $B/rom/build64.z64 $O/guest.log 3600

# the video and a window of it
python3 tools/video/assemble.py $O/cap -o $HOME/videos/build64-e1m1-<sha>.mp4
python3 tools/video/assemble.py $O/cap --start S --duration 20 -o $HOME/videos/build64-e1m1-<sha>-highlight.mp4
```

`$PACK` is the campaign pack the shipping ROM was built with. The capture is
about 150 KiB per presented frame (`frames.bin`); delete it once assembled.

## Timing

- Video: VI field ends on the video clock (48,681,818 Hz); the field period
  is constant (813,721 clocks), so the MP4's frame rate is the VI's.
- Audio: the AI's sample clock (system clock / sample period: 11,023.58 Hz
  for the game's 11,025 Hz request) declared as 11,024 Hz; `assemble.py`
  prints the drift that rounding gives at the end of the output (under
  0.04 ms per second).
- Both streams start at the same emulated instant (power-on, or `--start`).

## Measured: E1M1 completion, merge set 11 (2026-11-30)

ROM: 1cd9b2c (`build64-blood-1cd9b2c.z64`'s commit, campaign pack and
ROUTE_PAD) with the front-end hash interval and the scene; image 712,200
bytes as shipped; against the shipped ELF, 196 functions between
`engine/test/route.c` and `engine/ui/ui.c` (none in `plat/n64/hot.ld`) sit
96 bytes lower, every other function at its shipped address.

- Host check: game ticks 0..4334 equal the play route's host trace (Int8's
  `trace-1cd9b2c`); the level ends after game tick 4335 (kills 17/18,
  secrets 2/11), where the play scene instead loads E1M2.
- Cart: `tick 0 dd7afdc3e8dfd958` (the trace's; `26231c4510569961` before
  the game's free-slot hash, m8-savelate), `ui: level end map e1m1
  reason=1 kills=17/18 secrets=2/11 time=4335 game_tick=4335`; pace 4,741
  ticks, 4,627 frames, 0 dropped, batches 4513/114/0/0 over 158.76 s; AI 0
  underruns. Capture 694 MB (4,518 distinct frames), 159.5 s.
- `$HOME/videos/build64-e1m1-1cd9b2c.mp4`: 9,542 fields at 59.8262 Hz, 159.5 s,
  146.8 MB, audio drift 6.1 ms by the end; the highlight is `--start 41
  --duration 20` (flare pistol, the cultist, skull key, TNT on the zombies).
  A TNT flash's first frame and its sound's onset fall within 20 ms.
