/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/anim.c at befcdd0; see game/sw/LICENSE. */
/* The four cutscenes (docs/specs/sw-audio.md 7). The engine's player
 * (b64/snd.h eng_cut_*) decodes and shows the cook's frames; the game gives
 * anim.c's pacing (7.3: frame k's hold in 1/120 s), its sound cues by frame
 * (listener sounds), the skip buttons (7.4) and no brightness ramp (the
 * cart has no brightness setting: the game palette is drawn at Build
 * brightness 0, so the animation's palette is too). The front end calls
 * game_cutscene: animation 0 after the logo, 1-3 at a boss's level end
 * (game_stop_t.cutscene, swlevels.c), after its fade to black. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "sounds.h"
#include "anim.h"
#include "b64/game.h"
#include "b64/in.h"

#define CUT_FRAMES 512

typedef struct { int16_t frame, num; } CUT_CUE;

// anim.c's cues, frame numbers from 0 (anim.c counts from 1). Entry 622
// (ZC7) is a looping entry: as a listener sound it gets no voice (3.1).
static const CUT_CUE CueIntro[] = {{0, DIGI_NOMESSWITHWANG}, {4, DIGI_INTRO_SLASH}, {14, DIGI_INTRO_WHIRL}, {-1, 0}};
static const CUT_CUE CueSerp[] = {{0, DIGI_SERPTAUNTWANG}, {15, DIGI_SHAREND_TELEPORT}, {34, DIGI_WANGTAUNTSERP1},
    {50, DIGI_SHAREND_UGLY1}, {63, DIGI_SHAREND_UGLY2}, {-1, 0}};
static const CUT_CUE CueSumo[] = {{1, DIGI_JG41012}, {29, DIGI_HOTHEADSWITCH}, {41, DIGI_HOTHEADSWITCH},
    {58, DIGI_JG41028}, {-1, 0}};
static const CUT_CUE CueZilla[] = {{0, DIGI_ZC1}, {4, DIGI_JG94024}, {13, DIGI_ZC2}, {29, DIGI_ZC3}, {31, DIGI_ZC4},
    {36, DIGI_ZC5}, {62, DIGI_Z16043}, {62, DIGI_ZC6}, {62, DIGI_ZC7}, {71, DIGI_ZC7}, {72, DIGI_ZC4}, {76, DIGI_ZC5},
    {86, DIGI_ZC8}, {102, DIGI_ZC7}, {107, DIGI_ZC9}, {119, DIGI_JG94039}, {-1, 0}};
static const CUT_CUE *const CutCues[] = {CueIntro, CueSerp, CueSumo, CueZilla};

static uint16_t CutHold[CUT_FRAMES];
static int32_t CutAnim, CutFrames;

// anim.c's ototalclock steps: the intro 8 a frame (the first 360, the last
// 120), the serpent and Zilla 16 (the last 136), the sumo 10 (the first 40,
// the last 130).
static uint16_t
CutHoldOf(int32_t anim, int32_t k, int32_t frames)
{
    BOOL last = k == frames - 1;

    switch (anim)
    {
    case ANIM_INTRO:
        return k == 0 ? 360 : last ? 120 : 8;
    case ANIM_SUMO:
        return k == 0 ? 40 : last ? 130 : 10;
    default:
        return last ? 136 : 16;
    }
}

// Frame k is decoded at its time: its cues.
static void
CutCue(int32_t frame, void *ctx)
{
    const CUT_CUE *c;

    (void)ctx;
    for (c = CutCues[CutAnim]; c->frame >= 0; c++)
        if (c->frame == frame)
            PlaySoundListener(c->num);
}

// A started cutscene ended, played out or skipped (the front end, before
// the statistics): a boss's end goes on with the level end's track 3.
void
game_cutscene_end(int32_t anim)
{
    if (anim != ANIM_INTRO)
        PlaySong(NULL, 3, TRUE, TRUE);
}

int32_t
game_cutscene(int32_t anim)
{
    int32_t k;
    uint32_t skip;

    if (anim < ANIM_INTRO || anim > ANIM_ZILLA)
        return -1;
    // EndGameSequence: no sumo animation with the parental lock on
    if (anim == ANIM_SUMO && (gs.ParentalLock || Global_PLock))
        return -1;
    CutFrames = eng_cut_frames(anim);
    if (CutFrames <= 0 || CutFrames > CUT_FRAMES)
        return -1;
    for (k = 0; k < CutFrames; k++)
        CutHold[k] = CutHoldOf(anim, k, CutFrames);
    if (anim == ANIM_INTRO)
    {
        // the program start's track 2 goes on through the intro (sw-audio.md 6)
        PlaySong(NULL, 2, TRUE, FALSE);
        skip = B64_PAD_A | B64_PAD_B | B64_PAD_Z | B64_PAD_START | B64_PAD_UP | B64_PAD_DOWN | B64_PAD_LEFT |
            B64_PAD_RIGHT | B64_PAD_L | B64_PAD_R | B64_PAD_C_UP | B64_PAD_C_DOWN | B64_PAD_C_LEFT | B64_PAD_C_RIGHT;
    }
    else
    {
        // effects and music stop before animations 1-3 (7.1)
        StopFX();
        StopSong();
        skip = anim == ANIM_SERP ? B64_PAD_START | B64_PAD_B : 0;
    }
    CutAnim = anim;
    return eng_cut_start(anim, CutHold, skip, NULL, CutCue, NULL) ? -1 : 0;
}
