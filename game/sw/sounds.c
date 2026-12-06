/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/sounds.c at befcdd0; see game/sw/LICENSE. */
//-------------------------------------------------------------------------
/*
Copyright (C) 1997, 2005 - 3D Realms Entertainment

This file is part of Shadow Warrior version 1.2

Shadow Warrior is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

Original Source: 1997 - Frank Maddin and Jim Norwood
Prepared for public release: 03/28/2005 - Charlie Wiederhold, 3D Realms
*/
//-------------------------------------------------------------------------
#include "build.h"
#include "cache1d.h"

#include "keys.h"

#include "names2.h"
#include "mytypes.h"
#include "fx_man.h"
#include "music.h"
#include "cd.h"
#include "util_lib.h"
#include "gamedefs.h"
#include "config.h"


#include "panel.h"
#include "game.h"
#include "sounds.h"
#include "ai.h"
#include "net.h"

#include "cache.h"
#include "text.h"
#include "rts.h"
#include "menus.h"

#ifdef RENDERTYPEWIN
#include "winlayer.h"
#endif

extern USERp *User;
void DumpSounds(void);

// Parentally locked sounds list
int PLocked_Sounds[] = {
    483,328,334,335,338,478,450,454,452,453,456,457,458,455,460,462,
    461,464,466,465,467,463,342,371,254,347,350,432,488,489,490,76,339,
    499,500,506,479,480,481,482,78,600,467,548,547,544,546,545,542,541,540,
    539,536,529,525,522,521,515,516,612,611,589,625,570,569,567,565,
    558,557
};

BYTE RedBookSong[40] =
    {
    2,4,9,12,10, // Title and ShareWare levels
    5,6,8,11,12,5,10,4,6,9,7,10,8,7,9,10,11,5, // Registered levels
    11,8,7,13,5,6,  // Deathmatch levels
    13 // Fight boss
    };

// Global vars used by ambient sounds to set spritenum of ambient sounds for later lookups in
// the sprite array so FAFcansee can know the sound sprite's current sector location
BOOL Use_SoundSpriteNum = FALSE;
SHORT SoundSpriteNum = -1;  // Always set this back to -1 for proper validity checking!

BOOL CDInitialized = FALSE;
BOOL MusicInitialized = FALSE;
BOOL FxInitialized = FALSE;

void SoundCallBack(unsigned int num);

#define MUSIC_ID -65536

#define NUM_SAMPLES 10

char *BitNames[2] =
    {
    "8-bit", "16-bit"
    };

char *ChannelNames[2] =
    {
    "Mono", "Stereo"
    };

char *VoiceNames[8] =
    {
    "1", "2", "3", "4", "5", "6", "7", "8"
    };

int music;
int soundfx;
int num_voices;

int NumSounds = 0;

int angle;
int distance;
int voice;

int loopflag;

extern BOOL DemoMode;

//
// Includes digi.h to build the table
//

#define DIGI_TABLE
const VOC_INFO voc[] =
    {
#include "digi.h"
    };

#undef  DIGI_TABLE

int16_t voc_sample[SIZ(voc)];

// b64: the file names, in the transient unit gstart only (read once at
// game_init: game_init runs gstart's SW_GSTART_BOOT)
#define DIGI_NAMES
static const char voc_name[][14] UNIT_RODATA(gstart) =
    {
#include "digi.h"
    };
#undef  DIGI_NAMES

UNIT_CODE(gstart) void
SwVocResolve(void)
    {
    unsigned i;

    for (i = 0; i < SIZ(voc_name); i++)
        voc_sample[i] = voc_name[i][0] ? (int16_t)eng_snd_sample(voc_name[i]) : -1;
    }

////////////////////////////////////////////////////////////////////////////
// b64: the sound layer on b64/snd.h (docs/specs/sw-audio.md).
//
// R1: the simulation never reads playback. PlaySound returns -1 to every
// caller, FX_SoundActive and the other FX_* stubs the simulation still calls
// answer "not playing" (stubs.c), the player's talking state is set and
// cleared within the request. What plays is the sound layer's: the 3D sound
// list (records in SndRecord, outside the game state row), the voices'
// handles, the per-site gates (R2: PlaySoundGate), the player voices, the
// nuke countdown and the music. None of it is in the state hash or a save.
// The layer draws from its own generator, so the C library generator's
// sequence is the sound-off one.
////////////////////////////////////////////////////////////////////////////

// the 3D sound list's records: the host's peak 79 ($yamato and $dozer
// skill 3 with --fight --play, 6,000 ticks; their long sets 71 and 41;
// $bullet 44), voices held until taken; 128 is that and a quarter more
#define SND_RECORDS 128
static VOC3D_INFO SndRecord[SND_RECORDS];
static VOC3D_INFOp SndFree;             // free records, by next
static BOOL SndPoolReady;
static BOOL SndInserted;                // the last PlaySound put a record on the list
static uint32_t SndSeed = 1;
static int SndTalkVoice[SW_PLAYER_SLOTS] = {-1, -1, -1, -1};
static int SndTalkNum[SW_PLAYER_SLOTS] = {-1, -1, -1, -1};
static int SndNukeVoice[SW_PLAYER_SLOTS] = {-1, -1, -1, -1};
static BOOL SndLevelEnded;

// 2^(4k / 1200) in 16.16 for k = -125..125: the pitch in cents in the mixer's
// 4-cent steps, rounded down (sw-audio.md 3.4)
static const uint32_t SndPitchQ16[251] =
    {
    49097, 49210, 49324, 49438, 49552, 49667, 49782, 49897, 50012, 50128,
    50244, 50360, 50477, 50594, 50711, 50828, 50945, 51063, 51181, 51300,
    51419, 51537, 51657, 51776, 51896, 52016, 52136, 52257, 52378, 52499,
    52620, 52742, 52864, 52986, 53109, 53232, 53355, 53478, 53602, 53726,
    53850, 53975, 54100, 54225, 54350, 54476, 54602, 54728, 54855, 54982,
    55109, 55236, 55364, 55492, 55621, 55749, 55878, 56008, 56137, 56267,
    56397, 56528, 56658, 56789, 56921, 57052, 57184, 57317, 57449, 57582,
    57715, 57849, 57983, 58117, 58251, 58386, 58521, 58656, 58792, 58928,
    59064, 59201, 59338, 59475, 59613, 59751, 59889, 60027, 60166, 60305,
    60445, 60585, 60725, 60865, 61006, 61147, 61289, 61430, 61573, 61715,
    61858, 62001, 62144, 62288, 62432, 62576, 62721, 62866, 63012, 63158,
    63304, 63450, 63597, 63744, 63891, 64039, 64187, 64336, 64485, 64634,
    64783, 64933, 65083, 65234, 65385, 65536, 65688, 65840, 65992, 66144,
    66297, 66451, 66605, 66759, 66913, 67068, 67223, 67378, 67534, 67691,
    67847, 68004, 68161, 68319, 68477, 68635, 68794, 68953, 69113, 69273,
    69433, 69594, 69755, 69916, 70078, 70240, 70402, 70565, 70728, 70892,
    71056, 71220, 71385, 71550, 71716, 71882, 72048, 72214, 72381, 72549,
    72717, 72885, 73054, 73223, 73392, 73562, 73732, 73902, 74073, 74245,
    74416, 74589, 74761, 74934, 75107, 75281, 75455, 75630, 75805, 75980,
    76156, 76332, 76509, 76686, 76863, 77041, 77219, 77398, 77577, 77756,
    77936, 78116, 78297, 78478, 78659, 78841, 79024, 79207, 79390, 79573,
    79758, 79942, 80127, 80312, 80498, 80684, 80871, 81058, 81245, 81433,
    81622, 81811, 82000, 82190, 82380, 82570, 82761, 82953, 83145, 83337,
    83530, 83723, 83916, 84111, 84305, 84500, 84696, 84892, 85088, 85285,
    85482, 85680, 85878, 86077, 86276, 86475, 86675, 86876, 87077, 87278,
    87480,
    };

// The sound layer's generator (the original drew the C library's).
static int
SndRandomRange(int range)
    {
    SndSeed = SndSeed * 1103515245u + 12345u;
    return(range > 0 ? (int)((SndSeed >> 16) % (uint32_t)range) : 0);
    }

static int32_t
SndPitch(int cents)
    {
    int k = cents >> 2;                 // rounded down

    if (k < -125) k = -125;
    if (k > 125) k = 125;
    return((int32_t)SndPitchQ16[k + 125]);
    }

static BOOL
SndActive(int handle)
    {
    return(handle >= 0 && eng_snd_voice_playing(handle));
    }

static void
SndStop(int handle)
    {
    if (handle >= 0)
        eng_snd_voice_stop(handle);
    }

// The oracle's mixer's levels for pan position a (0..31) and distance index
// v (0..255): the near channel at L, the far one down to 0 at a quarter turn
// (sw-audio.md 3.3); the user's stereo flip swaps them.
static void
SndLevels(int angle, int dist, int32_t *left, int32_t *right)
    {
    int s = (dist < 0 ? 0 : dist > 255 ? 255 : dist) >> 2;
    int32_t L = 255 * (63 - s) / 63, l, r;
    int a = angle & 31;

    if (a <= 8)
        r = L, l = L - L * a / 8;
    else if (a <= 16)
        r = L, l = L - L * (16 - a) / 8;
    else if (a <= 24)
        l = L, r = L - L * (a - 16) / 8;
    else
        l = L, r = L - L * (32 - a) / 8;
    if (gs.FlipStereo)
        *left = r, *right = l;
    else
        *left = l, *right = r;
    }

static void
SndPan3D(int handle, int angle, int dist)
    {
    int32_t l, r;

    if (handle < 0)
        return;
    SndLevels(angle, dist, &l, &r);
    eng_snd_voice_levels(handle, l, r);
    }

// Entry num's sample at levels left/right, pitch in cents, priority: the
// engine's voice handle or -1.
static int
SndVoice(int num, int32_t left, int32_t right, int pitch, int priority, BOOL loop)
    {
    if (num < 0 || num >= DIGI_MAX || voc_sample[num] < 0)
        return(-1);
    if (priority < 0) priority = 0;
    if (priority > 255) priority = 255;
    return(eng_snd_voice_play(voc_sample[num], left, right, SndPitch(pitch), priority,
        loop ? ENG_SND_VOICE_LOOP : 0));
    }

// A listener sound (menus, cutscene cues): full level, centred, pitch 0.
static int
SndListener(int num)
    {
    if (num < 0 || num >= DIGI_MAX || (voc[num].voc_flags & vf_loop))
        return(-1);                     // a looping listener sound gets no voice (3.1)
    return(SndVoice(num, 255, 255, 0, voc[num].priority, FALSE));
    }

static int SndPlay(int num, int *x, int *y, int *z, Voc3D_Flags flags);

// R2: a site of the simulation that asked "still playing?" before its
// request keeps its voice in its own handle variable (which the simulation
// reads only through FX_SoundActive, answering 0): the request is dropped
// while that voice plays. One gate per site, as the original's one handle.
int
PlaySoundGate(int *gate, int num, int *x, int *y, int *z, Voc3D_Flags flags)
    {
    if (!SndActive(*gate))
        *gate = SndPlay(num, x, y, z, flags);
    return(-1);
    }

// A gate's voice, for drawing code (the rail gun's lock-on tone).
BOOL
SoundGateActive(int gate)
    {
    return(SndActive(gate));
    }

void
StopSoundGate(int *gate)
    {
    SndStop(*gate);
    *gate = -1;
    }

// A listener sound of entry num (cutscene cues, sw-audio.md 7.3).
void
PlaySoundListener(int num)
    {
    if (gs.FxOn)
        SndListener(num);
    }

// The nuke countdown's lines: stopped when the armed nuke is put away.
int
PlaySoundNuke(PLAYERp pp, int num, int *x, int *y, int *z, Voc3D_Flags flags)
    {
    int p = (int)(pp - Player);

    if (p >= 0 && p < SW_PLAYER_SLOTS)
        SndNukeVoice[p] = SndPlay(num, x, y, z, flags);
    return(-1);
    }

void
StopSoundNuke(PLAYERp pp)
    {
    int p = (int)(pp - Player);

    if (p >= 0 && p < SW_PLAYER_SLOTS)
        {
        SndStop(SndNukeVoice[p]);
        SndNukeVoice[p] = -1;
        }
    }

// The player's voice (one at a time per player): stopped by the death
// scream, on leaving water (num -1: whatever he says) and on landing after a
// long fall (num DIGI_FALLSCREAM: only that).
void
PlayerVoiceStop(PLAYERp pp, int num)
    {
    int p = (int)(pp - Player);

    if (p < 0 || p >= SW_PLAYER_SLOTS || (num >= 0 && SndTalkNum[p] != num))
        return;
    SndStop(SndTalkVoice[p]);
    SndTalkVoice[p] = -1;
    SndTalkNum[p] = -1;
    }

//
// Includes ambient.h to build the table of ambient sounds for game
//

#define AMBIENT_TABLE
AMB_INFO ambarray[] =
    {
#include "ambient.h"
    };
#undef  AMBIENT_TABLE
#define MAX_AMBIENT_SOUNDS 82

#define MAXSONGS        10              // This is the max songs per episode

// 3d sound engine function prototype
VOC3D_INFOp Insert3DSound(void);

#if 0
// DEBUG
char *globsndata[DIGI_MAX], *globvpdata[DIGI_MAX];
int glength[DIGI_MAX];
#endif

/*
===================
=
= My stuff
=
===================
*/

int PlayerPainVocs[] = {
    DIGI_PLAYERPAIN1,
    DIGI_PLAYERPAIN2,
    DIGI_PLAYERPAIN3,
    DIGI_PLAYERPAIN4,
    DIGI_PLAYERPAIN5
};

// Don't have these sounds yet
int PlayerLowHealthPainVocs[] = {
    DIGI_HURTBAD1,
    DIGI_HURTBAD2,
    DIGI_HURTBAD3,
    DIGI_HURTBAD4,
    DIGI_HURTBAD5
};

int TauntAIVocs[] = {
    DIGI_TAUNTAI1,
    DIGI_TAUNTAI2,
    DIGI_TAUNTAI3,
    DIGI_TAUNTAI4,
    DIGI_TAUNTAI5,
    DIGI_TAUNTAI6,
    DIGI_TAUNTAI7,
    DIGI_TAUNTAI8,
    DIGI_TAUNTAI9,
    DIGI_TAUNTAI10,
    DIGI_COWABUNGA,
    DIGI_NOCHARADE,
    DIGI_TIMETODIE,
    DIGI_EATTHIS,
    DIGI_FIRECRACKERUPASS,
    DIGI_HOLYCOW,
    DIGI_HAHA2,
    DIGI_HOLYPEICESOFCOW,
    DIGI_HOLYSHIT,
    DIGI_HOLYPEICESOFSHIT,
    DIGI_PAYINGATTENTION,
    DIGI_EVERYBODYDEAD,
    DIGI_KUNGFU,
    DIGI_HOWYOULIKEMOVE,
    DIGI_HAHA3,
    DIGI_NOMESSWITHWANG,
    DIGI_RAWREVENGE,
    DIGI_YOULOOKSTUPID,
    DIGI_TINYDICK,
    DIGI_NOTOURNAMENT,
    DIGI_WHOWANTSWANG,
    DIGI_MOVELIKEYAK,
    DIGI_ALLINREFLEXES
};

int PlayerGetItemVocs[] = {
    DIGI_GOTITEM1,
    DIGI_HAHA1,
    DIGI_BANZAI,
    DIGI_COWABUNGA,
    DIGI_TIMETODIE
};

int PlayerYellVocs[] = {
    DIGI_PLAYERYELL1,
    DIGI_PLAYERYELL2,
    DIGI_PLAYERYELL3
};

extern unsigned char lumplockbyte[];

#if 0
// DEBUG
void CheckSndData( char *file, int line )
    {
    short i;

    //return;

    for (i = 0; i<DIGI_MAX ; i++)
        {
        if (!globsndata[i] && !globvpdata[i]) continue;

        if (memcmp(globsndata[i], globvpdata[i], glength[i]) != 0)
            {
            printf("%s %d\n",file,line);
            printf("CheckSndData: Data is not the same! num = %d",i);
            exit(0);
            }
        }
    }
#endif

//
// Routine called when a sound is finished playing
//

void
SoundCallBack(unsigned int num)
    {
    if ((int) num == MUSIC_ID)
        {
        return;
        }

    // RTS sounds are negative
    if ((int)num < 0)
        {
        ASSERT(-num < 11);
        lumplockbyte[-num]--;
        return;
        }
    }

//

UNIT_CODE(gstart) void
ClearSoundLocks(void)
{
    unsigned i;

    for(i = 0; i < 11; i++)
        {
        if(lumplockbyte[i] >= 200)
            lumplockbyte[i] = 199;
        }
}

VOID
UnInitSound(VOID)
    {
    SoundShutdown();
    MusicShutdown();
    }

VOID
InitFX(VOID)
    {
    //ExternalSoundMod();

    // Select which cards to use
    SoundStartup();

    // Get the current volume of the music and sound fx
    gs.SoundVolume = FX_GetVolume();

    // Set up our fx callback so we can display the sounds that are playing
    FX_SetCallBack(SoundCallBack);
    }

VOID
InitMusic(VOID)
    {
    // Select which cards to use
    MusicStartup();
    //SendGeneralMidiSysX();
    }

#ifdef SW_PC_FRONTEND /* b64: the PC's sound replacement file */
VOID
ExternalSoundMod(VOID)
    {
    FILE *fin;
    VOC_INFOp vp;
    char name[40];
    char new_name[40];
    int pitch_lo, pitch_hi;
    int ret;

    fin = fopen("swextern.snd", "r");

    if (!fin)
        return;

    while (TRUE)
        {
        ret = fscanf(fin, "%s %s %d %d", name, new_name, &pitch_lo, &pitch_hi);

        if (ret == EOF)
            break;

        for (vp = voc; vp < &voc[SIZ(voc)]; vp++)
            {
            if (!vp->name[0])
                continue;

            if (!Bstrcasecmp(name, vp->name))
                {
                // vp->priority = pri;
                strcpy(vp->name, new_name);
                vp->pitch_lo = pitch_lo;
                vp->pitch_hi = pitch_hi;
                }
            }
        }

    fclose(fin);
    }
#endif

// b64: music is the cart's CD tracks (sw-audio.md 6, eng_snd_music_play):
// restart or keep, loop or once. Without the track (a cart with no CD
// tracks, the shareware: the original's CD path is !SW_SHAREWARE) the song
// file the game names is the cart's song (eng_snd_song: the original's
// MIDI path; -1 when the cart has no such song, as a file it could not
// load). The PC's OGG tracks and song files played as voices are not on
// the cart.
BOOL
PlaySong(char *song_file_name, int cdaudio_track, BOOL loop, BOOL restart)
{
    uint32_t flags = (loop ? ENG_SND_MUSIC_LOOP : 0) | (restart ? ENG_SND_MUSIC_RESTART : 0);

    if (!gs.MusicOn || DemoMode)
        return FALSE;
    if (cdaudio_track > 0 && !SW_SHAREWARE && eng_snd_music_tracks() > 0)
        {
        eng_snd_music_play(cdaudio_track, flags);
        if (eng_snd_music_playing() == cdaudio_track)
            return TRUE;
        }
    return(song_file_name && song_file_name[0] && eng_snd_song(song_file_name, flags) == 0);
}

VOID
StopFX(VOID)
    {
    eng_snd_stop_all();
    }

void
StopSong(VOID)
{
    if (DemoMode)
        return;
    eng_snd_music_play(0, 0);
}

UNIT_CODE(mp) VOID
PauseSong(BOOL pauseon)
{
    if (!gs.MusicOn) return;
    eng_snd_music_pause(pauseon ? 1 : 0);
}

// b64: the volumes are the engine's options (eng_snd_volume).
void
SetSongVolume(int volume)
{
    (void)volume;
}

BOOL
SongIsPlaying(void)
{
    return(gs.MusicOn && eng_snd_music_playing() != 0);
}

VOID
StopSound(VOID)
    {
    StopFX();
    StopSong();
    }

//
// Sound Distance Calculation
//

#define MAXLEVLDIST 19000   // The higher the number, the further away you can hear sound

// b64: floor(sqrt(n)), bit by bit.
static uint32_t SoundRoot(uint64_t n)
    {
    uint64_t r = 0, bit = (uint64_t)1 << 62;

    while (bit > n)
        bit >>= 2;
    while (bit)
        {
        if (n >= r + bit)
            {
            n -= r + bit;
            r = (r >> 1) + bit;
            }
        else
            r >>= 1;
        bit >>= 2;
        }
    return(r);
    }

// b64: the original's doubles in integers (no floating point in game/, PORT.md 4).
// It returns floor(R * 256 / MAXLEVLDIST) clamped to 0..255, R real; 256 R lies
// at least 1/(2 * 256 R) from any whole number it does not equal, far more than
// the doubles' rounding at R < 2^24, so the integer floors give its results.
short
SoundDist(int x, int y, int z, int basedist)
    {
    uint32_t tx, ty, tz, decay, root;
    uint64_t sqrdist, b2;
    extern short screenpeek;

    #define DECAY_CONST 4000


    tx = abs(Player[screenpeek].posx - x);
    ty = abs(Player[screenpeek].posy - y);
    tz = abs((Player[screenpeek].posz - z) >> 4);

    // Use the Pythagreon Theorem to compute the magnitude of a 3D vector
    sqrdist = (uint64_t)tx*tx + (uint64_t)ty*ty + (uint64_t)tz*tz;

    if(basedist < 0) // if basedist is negative
        {
        // original: decayshift = 2 << decay; |basedist| / decayshift >= sqrt(sqrdist) -> 0,
        // else retval = sqrt(sqrdist) * decay
        b2 = (uint64_t)labs(basedist) * (uint64_t)labs(basedist);
        decay = labs(basedist) / DECAY_CONST;
        if ((2 * decay + 2 < 64 ? b2 >> (2 * decay + 2) : 0) >= sqrdist || decay == 0)
            return(0);
        if (decay >= MAXLEVLDIST || sqrdist >= (uint64_t)MAXLEVLDIST * MAXLEVLDIST ||
            sqrdist * decay * decay >= (uint64_t)MAXLEVLDIST * MAXLEVLDIST)
            return(255);
        root = SoundRoot((sqrdist * decay * decay) << 16);    // floor(256 * retval)
        return(root / MAXLEVLDIST);
        }

    // original: basedist > sqrt(sqrdist) -> 0, else retval = sqrt(sqrdist) - basedist
    if ((uint64_t)basedist * (uint64_t)basedist > sqrdist)
        return(0);
    root = SoundRoot(sqrdist << 16);                             // floor(256 * sqrt(sqrdist))
    root = (root - 256 * (uint32_t)basedist) / MAXLEVLDIST;
    return(root > 255 ? 255 : root);
    }

//
// Angle calcuations - may need to be checked to make sure they are right
//

short
SoundAngle(int x, int y)
    {
    extern short screenpeek;

    short angle, delta_angle;

    angle = getangle(x - Player[screenpeek].posx, y - Player[screenpeek].posy);

    delta_angle = GetDeltaAngle(angle, Player[screenpeek].pang);

    // convert a delta_angle to a real angle if negative
    if (delta_angle < 0)
        delta_angle = NORM_ANGLE((1024 + delta_angle) + 1024);

    // convert 2048 degree angle to 32 degree angle
    return (delta_angle >> 6);
    }

int _PlayerSound(char *file, int line, int num, int *x, int *y, int *z, Voc3D_Flags flags, PLAYERp pp)
//PlayerSound(int num, int *x, int *y, int *z, Voc3D_Flags flags, PLAYERp pp)
{
    VOC_INFOp vp;

    if (Prediction)
        return 0;

    if (pp < Player || pp >= Player + SW_PLAYER_SLOTS)
        {
        TerminateGame();
        printf("Player Sound invalid player: file %s, line %d\n",file,line);
        exit(0);
        }

    PRODUCTION_ASSERT(pp >= Player && pp < Player+SW_PLAYER_SLOTS);
    PRODUCTION_ASSERT(num >= 0 && num < DIGI_MAX);

    if (TEST(pp->Flags, PF_DEAD)) return 0; // You're dead, no talking!

    // If this is a player voice and he's already yacking, forget it.
    vp = &voc[num];
    if (vp == NULL)
        {
        TerminateGame();
        printf("vp == NULL in PlayerSound, num = %d\n",num);
        exit(0);
        }

    // Not a player voice, bail.
    if(vp->priority != PRI_PLAYERVOICE && vp->priority != PRI_PLAYERDEATH)
        return 0;

    // He wasn't talking, but he will be now.
    if(!pp->PlayerTalking)
    {
        int p = (int)(pp - Player);

        pp->PlayerTalking = TRUE;
        pp->TalkVocnum = num;   // Set the voc number
        // b64: the voice is the sound layer's, one per player, the request
        // dropped while it plays (R2); the simulation's talking state is set
        // and cleared here as with no voice (R1)
        if (!SndActive(SndTalkVoice[p]))
            {
            SndTalkVoice[p] = SndPlay(num, x, y, z, flags);
            SndTalkNum[p] = SndTalkVoice[p] >= 0 ? num : -1;
            }
        pp->TalkVocHandle = -1;
        if(pp->TalkVocHandle < 0)
        {
            pp->PlayerTalking = FALSE;
            pp->TalkVocnum = -1;
            pp->TalkVocHandle = -1;
        }
    }

    return 0;
}

// b64: the PC read every sound file into its cache here (and failed for a
// file it could not open); the port has no such cache, so the request
// fails as the port's file reads did (sw-audio.md 8.2: the engine plays
// voc_sample).
UNIT_CODE(gstart) BOOL CacheSound(int num, int type)
    {
    (void)type;
    PRODUCTION_ASSERT(num >= 0 && num < DIGI_MAX);
    return(FALSE);
    }

////////////////////////////////////////////////////////////////////////////
// Play a sound
////////////////////////////////////////////////////////////////////////////

#define SOUND_UNIT  MAXLEVLDIST/255
// NOTE: If v3df_follow == 1, x,y,z are considered literal coordinates
// b64: the original's PlaySound, the sound layer's: returns the engine's
// voice handle (sound side only; PlaySound gives the simulation -1, R1).
static int
SndPlay(int num, int *x, int *y, int *z, Voc3D_Flags flags)
    {
    VOC_INFOp vp;
    VOC3D_INFOp v3p;
    int pitch = 0;
    short angle, sound_dist;
    int tx, ty, tz;
    BYTE priority;
    SPRITEp sp=NULL;
    int32_t left, right;

    // DEBUG
	//extern BOOL Pachinko_Win_Cheat;

    SndInserted = FALSE;

    // Don't play game sounds when in menus
    //if (UsingMenus && (*x!=0 || *y!=0 || *z!=0)) return(-1);

    // Weed out parental lock sounds if PLock is active
    if (gs.ParentalLock || Global_PLock)
        {
        unsigned i;

        // b64: the original's bound was sizeof (bytes), read past the list
        for (i=0; i<SIZ(PLocked_Sounds); i++)
            {
            if (num == PLocked_Sounds[i])
                return(-1);
            }
        }

    if (Prediction)
        return(-1);

    if (!gs.FxOn)
        return(-1);

    PRODUCTION_ASSERT(num >= 0 && num < DIGI_MAX);

    // Reset voice
    voice = -1;

    // This is used for updating looping sounds in Update3DSounds
    if (Use_SoundSpriteNum && SoundSpriteNum >= 0)
        {
        ASSERT(SoundSpriteNum >= 0 && SoundSpriteNum < MAXSPRITES);
        sp = &sprite[SoundSpriteNum];
        }

    if (gs.Ambient && TEST(flags,v3df_ambient) && !TEST(flags,v3df_nolookup))  // Look for invalid ambient numbers
    {
        if(num < 0 || num > MAX_AMBIENT_SOUNDS)
        {
            // b64: the original's on-screen message is a player record write
            // (R1); logged instead
            buildprintf("sw: invalid ambient sound number %d\n", num);
            return(-1);
        }
    }


    // Call queue management to add sound to play list.
    // 3D sound manager will update playing sound 10x per second until
    // the sound ends, at which time it is removed from both the 3D
    // sound list as well as the actual cache.
    v3p = Insert3DSound();
    if (!v3p)
        return(-1);                     // b64: the list's records are all in use
    SndInserted = TRUE;

    // If the ambient flag is set, do a name conversion to point to actual
    // digital sound entry.
    v3p->num = num;
    v3p->priority = 0;
    v3p->FX_Ok = FALSE; // Hasn't played yet

    if (gs.Ambient && TEST(flags,v3df_ambient) && !TEST(flags,v3df_nolookup))
        {
            v3p->maxtics = SndRandomRange(ambarray[num].maxtics);
            flags |= ambarray[num].ambient_flags;   // Add to flags if any
            num = ambarray[num].diginame;
        }

    PRODUCTION_ASSERT(num >= 0 && num < DIGI_MAX);


    // Assign voc to voc pointer
    vp = &voc[num];
    if (UsingMenus && *x==0 && *y==0 && *z==0)  // Menus sound outdo everything
        priority = 100;
    else
        priority = vp->priority;
    v3p->vp = vp;

    // Assign voc info to 3d struct for future reference
    v3p->x = x;
    v3p->y = y;
    v3p->z = z;
    v3p->fx = *x;
    v3p->fy = *y;
    v3p->fz = *z;
    v3p->flags = flags;

    if (flags & v3df_follow)
        {
        tx = *x;
        ty = *y;
        if (!z)
            tz = 0;                     // Some sound calls don't have a z
        // value
        else
            tz = *z;
        }
    else
        {
        // Don't use pointers to coordinate values.
        tx = v3p->fx;
        ty = v3p->fy;
        tz = v3p->fz;
        }

    // Special case stuff for sounds being played in a level
    if(*x==0 && *y==0 && *z==0)
        tx = ty = tz = 0;

    if ((vp->voc_flags & vf_loop) && Use_SoundSpriteNum && SoundSpriteNum >= 0 && sp)
        {
        tx=sp->x;
        ty=sp->y;
        tz=sp->z;
        //CON_Message("Using sp to set tx=%ld,ty=%ld,tz=%ld",tx,ty,tz);
        }

    // Calculate sound angle
    if (flags & v3df_dontpan)               // If true, don't do panning
        angle = 0;
    else
        angle = SoundAngle(tx, ty);

    // Calculate sound distance
    if(tx == 0 && ty == 0 && tz == 0)
        sound_dist = 255;  // Special case for menus sounds,etc.
    else
        sound_dist = SoundDist(tx, ty, tz, VOC_DISTANCE(vp));

    v3p->doplr_delta = sound_dist;      // Save of distance for doppler
    // effect

//  //DSPRINTF(ds,"sound dist = %d\n",sound_dist);
//  MONO_PRINT(ds);

    // Can the ambient sound see the player?  If not, tone it down some.
    if ((vp->voc_flags & vf_loop) && Use_SoundSpriteNum && SoundSpriteNum >= 0)
        {
        PLAYERp pp = Player+screenpeek;

        //MONO_PRINT("PlaySound:Checking sound cansee");
        if (!FAFcansee(tx, ty, tz, sp->sectnum,pp->posx, pp->posy, pp->posz, pp->cursectnum))
            {
            //MONO_PRINT("PlaySound:Reducing sound distance");
            sound_dist += ((sound_dist/2)+(sound_dist/4));  // Play more quietly
            if(sound_dist > 255) sound_dist = 255;

            // Special Cases
            if(num == DIGI_WHIPME) sound_dist = 255;
            }
        }

    // Assign ambient priorities based on distance
    if (gs.Ambient && TEST(flags, v3df_ambient))
        {
        v3p->priority = v3p->vp->priority - (sound_dist / 26);
        priority = v3p->priority;
        }

    if (voc_sample[num] < 0)            // b64: no such sample in the pack (was CacheSound)
        {
        v3p->flags = v3df_kill;
        v3p->handle = -1;
        v3p->dist = 0;
        v3p->deleted = TRUE;            // Sound init failed, remove it!
        return(-1);
        }

    if (sound_dist < 5)
        angle = 0;

    // Check for pitch bending
    if (vp->pitch_lo > vp->pitch_hi)
        ASSERT(vp->pitch_lo <= vp->pitch_hi);

    if (vp->pitch_hi == vp->pitch_lo)
        pitch = vp->pitch_lo;
    else
    if (vp->pitch_hi != vp->pitch_lo)
        pitch = vp->pitch_lo + (SndRandomRange(vp->pitch_hi - vp->pitch_lo));

    #if 0
    // DEBUG
    if (Pachinko_Win_Cheat)
        {
        CheckSndData( __FILE__, __LINE__ );
        Pachinko_Win_Cheat = FALSE;
        CON_Message("S O U N D S   C H E C K E D");
        }
    #endif

    // Request playback and play it as a looping sound if flag is set.
    if (vp->voc_flags & vf_loop)
        {
        short loopvol=0;

        if((loopvol = 255-sound_dist) <= 0)
            loopvol = 0;

        if(sound_dist < 255 || (flags & v3df_init))
            {
            voice = SndVoice(num, loopvol, loopvol, pitch, priority, TRUE);
            }
        else
            voice = -1;

        }
    else
    //if(!flags & v3df_init)  // If not initing sound, play it
        if(tx==0 && ty==0 && tz==0) // It's a non-inlevel sound
            {
            voice = SndVoice(num, 255, 255, pitch, priority, FALSE);
            }
        else // It's a 3d sound
            {
            if (sound_dist < 255)
                {
                SndLevels(angle, sound_dist, &left, &right);
                voice = SndVoice(num, left, right, pitch, priority, FALSE);
                }
            else
                voice = -1;
            }

    // If sound played, update our counter
    if (voice >= 0)
        {
        //vp->playing++;
        v3p->FX_Ok = TRUE;
        }

    // Assign voc info to 3d struct for future reference
    v3p->handle = voice;                // Save the current voc handle in struct
    v3p->dist = sound_dist;
    v3p->tics = 0;                      // Reset tics
    if (flags & v3df_init)
        v3p->flags ^= v3df_init;        // Turn init off now

    return(voice);
    }

// The simulation's request: played by the sound layer, "no voice" to the
// caller (R1).
int
PlaySound(int num, int *x, int *y, int *z, Voc3D_Flags flags)
    {
    SndPlay(num, x, y, z, flags);
    return(-1);
    }

VOID PlaySoundRTS(int rts_num)
    {
    char *rtsptr;
    int voice=-1;

    if (RTS_NumSounds() <= 0 || !gs.FxOn)
        return;

    rtsptr = (char *)RTS_GetSound (rts_num - 1);

    ASSERT(rtsptr);

    voice = FX_PlayAuto3D(rtsptr, RTS_SoundLength(rts_num - 1), 0, 0, 0, 255, -rts_num);

    if (voice < FX_Ok)
        {
        lumplockbyte[rts_num]--;
        }
    }

///////////////////////////////////////////////


void FlipStereo(void)
    {
    FX_SetReverseStereo(gs.FlipStereo);
    }

void
SoundStartup(void)
    {
    int32 status;
    void * initdata = 0;
    int fxdevicetype;

    // if they chose None lets return
    if (FXDevice < 0) {
        gs.FxOn = FALSE;
        return;
    } else if (FXDevice == 0) {
        fxdevicetype = ASS_AutoDetect;
    } else {
        fxdevicetype = FXDevice - 1;
    }

    #ifdef RENDERTYPEWIN
    initdata = (void *) win_gethwnd();
    #endif

    //gs.FxOn = TRUE;

        status = FX_Init(fxdevicetype, NumVoices, &NumChannels, &NumBits, &MixRate, initdata);
        if (status == FX_Ok)
            {
            FxInitialized = TRUE;
            FX_SetVolume(gs.SoundVolume);
            buildprintf("FX driver is %s\n", FX_GetCurrentDriverName());

             if (gs.FlipStereo)
                FX_SetReverseStereo(!FX_GetReverseStereo());
            }
    if (status != FX_Ok)
        {
        buildprintf("Sound error: %s\n",FX_ErrorString(FX_Error));
        }

    status = FX_SetCallBack(SoundCallBack);

    if (status != FX_Ok)
        {
        buildprintf("Sound error: %s\n",FX_ErrorString(FX_Error));
        }

    }

/*
===================
=
= SoundShutdown
=
===================
*/

void
SoundShutdown(void)
    {
    int32 status;

    // if they chose None lets return
    if (FXDevice < 0)
        {
        return;
        }

    if (!FxInitialized)
        return;

    status = FX_Shutdown();
    if (status != FX_Ok)
        {
        buildprintf("Sound error: %s\n",FX_ErrorString(FX_Error));
        }
    }


/*
===================
=
= MusicStartup
=
===================
*/

void loadtmb(void)
{
    unsigned char tmb[8000];
    int fil, l;

    fil = kopen4load("swtimbr.tmb",0);
    if(fil == -1)
        return;

    l = kfilelength(fil);
    kread(fil,tmb,l);
    MUSIC_RegisterTimbreBank(tmb);
    kclose(fil);
}

void MusicStartup( void )
    {
    int32 status;
    int devicetype;

    // if they chose None lets return
    if (MusicDevice < 0)
        {
        gs.MusicOn = FALSE;
        return;
        }
    else if (MusicDevice == 0)
        {
        devicetype = ASS_AutoDetect;
        }
    else
        {
        devicetype = MusicDevice - 1;
        }

    status = CD_Init(devicetype);

    if (status != CD_Ok)
        {
        buildprintf("CD error: %s\n", CD_ErrorString(status));
        }
    else
        {
        CDInitialized = TRUE;
        }

    status = MUSIC_Init( devicetype, MusicParams );

    if ( status == MUSIC_Ok )
        {
        MusicInitialized = TRUE;
        MUSIC_SetVolume( gs.MusicVolume );
        buildprintf("Music driver is %s\n", MUSIC_GetCurrentDriverName());
        }
    else
        {
        buildprintf("Music error: %s\n",MUSIC_ErrorString(MUSIC_ErrorCode));
        gs.MusicOn = FALSE;
        }

    if (MusicInitialized)
       loadtmb();
    }

void COVER_SetReverb(int amt)
    {
    FX_SetReverb(amt);
    }

/*
===================
=
= MusicShutdown
=
===================
*/

void
MusicShutdown(void)
    {
    int32 status;

    if (CDInitialized)
        CD_Shutdown();

    // if they chose None lets return
    if (MusicDevice < 0)
        return;

    if (!MusicInitialized)
        return;

    StopSong();

    status = MUSIC_Shutdown();
    if (status != MUSIC_Ok)
        {
        buildprintf("Music error: %s\n",MUSIC_ErrorString(MUSIC_ErrorCode));
        }
    }

///////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////
//
//  3D sound engine
//  Sound management routines that keep a list of
//  all sounds being played in a level.
//  Doppler and Panning effects are achieved here.
//
///////////////////////////////////////////////
// Declare and initialize linked list of vocs.
VOC3D_INFOp voc3dstart = NULL;
VOC3D_INFOp voc3dend = NULL;

//////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////
// Initialize new vocs in the 3D sound queue
///////////////////////////////////////////////
VOC3D_INFOp
InitNew3DSound(VOC3D_INFOp v3p)
{
    v3p->handle = -1;                    // Initialize handle to new sound
    // value
    v3p->owner = -1;
    v3p->deleted = FALSE;                // Used for when sound gets deleted

    return(v3p);
}

///////////////////////////////////////////////
// Inserts new vocs in the 3D sound queue
///////////////////////////////////////////////
VOC3D_INFOp
Insert3DSound(void)
    {
    VOC3D_INFOp vp, old;

    // b64: a record of the sound layer's pool (the original allocated it in
    // the game's heap: sound state, R3); NULL when all are in use
    if (!SndPoolReady)
        {
        int i;

        SndFree = NULL;
        for (i = SND_RECORDS - 1; i >= 0; i--)
            {
            SndRecord[i].next = SndFree;
            SndFree = &SndRecord[i];
            }
        SndPoolReady = TRUE;
        }
    vp = SndFree;
    if (!vp)
        return(NULL);
    SndFree = vp->next;
    memset(vp,0xCC,sizeof(VOC3D_INFO)); // Zero out the memory

    if (!voc3dend)                      // First item in list
        {
        vp->next = vp->prev = NULL;
        voc3dend = vp;
        voc3dstart = vp;
        InitNew3DSound(vp);
        return (vp);
        }

    old = voc3dend;                     // Put it on the end
    old->next = vp;
    vp->next = NULL;
    vp->prev = old;
    voc3dend = vp;

    InitNew3DSound(vp);
    return (vp);

    }

/////////////////////////////////////////////////////
// Deletes vocs in the 3D sound queue with no owners
/////////////////////////////////////////////////////
// b64: a record back to the sound layer's pool.
static void
SndRecordFree(VOC3D_INFOp vp)
    {
    vp->next = SndFree;
    SndFree = vp;
    }

void
DeleteNoSoundOwner(short spritenum)
    {
    VOC3D_INFOp vp, dp;

    vp = voc3dstart;

    while (vp)
        {
        dp = NULL;
        if (vp->owner == spritenum && vp->owner >= 0 && (vp->vp->voc_flags & vf_loop))
            {
            //DSPRINTF(ds,"Deleting owner %d\n",vp->owner);
            //MONO_PRINT(ds);

            // Make sure to stop active
            // sounds
            if (SndActive(vp->handle))
                {
                SndStop(vp->handle);
                }

            #if 0
            // Clean up the sound active counter for cacheing locks
            if (vp->FX_Ok) // Only decrement if sound ever played
                vp->vp->playing--; // Decrement instance of sound playing
            if (vp->vp->playing == 0 && vp->vp->lock > CACHE_UNLOCK_MAX)
                vp->vp->lock = CACHE_UNLOCK_MAX;
            #endif


            dp = vp;                    // Point to sound to be deleted

            if (vp->prev)
                {
                vp->prev->next = vp->next;
                }
            else
                {
                voc3dstart = vp->next;  // New first item
                if (voc3dstart)
                    voc3dstart->prev = NULL;
                }

            if (vp->next)
                {
                vp->next->prev = vp->prev;      // Middle element
                }
            else
                {
                voc3dend = vp->prev;    // Delete last element
                }
            }

        vp = vp->next;

        if (dp != NULL)
            SndRecordFree(dp);          // Return memory to heap
        }
    }

// This is called from KillSprite to kill a follow sound with no valid sprite owner
// Stops and active sound with the follow bit set, even play once sounds.
void DeleteNoFollowSoundOwner(short spritenum)
    {
    VOC3D_INFOp vp, dp;
    SPRITEp sp = &sprite[spritenum];

    vp = voc3dstart;

    while (vp)
        {
        dp = NULL;
        // If the follow flag is set, compare the x and y addresses.
        if ((vp->flags & v3df_follow) && vp->x == &sp->x && vp->y == &sp->y)
            {
            if (SndActive(vp->handle))
                {
                SndStop(vp->handle);
                }

            #if 0
            if (vp->FX_Ok) // Only decrement if sound ever played
                vp->vp->playing--; // Decrement instance of sound playing
            if (vp->vp->playing == 0 && vp->vp->lock > CACHE_UNLOCK_MAX)
                vp->vp->lock = CACHE_UNLOCK_MAX;
            #endif

            dp = vp;                    // Point to sound to be deleted

            if (vp->prev)
                {
                vp->prev->next = vp->next;
                }
            else
                {
                voc3dstart = vp->next;  // New first item
                if (voc3dstart)
                    voc3dstart->prev = NULL;
                }

            if (vp->next)
                {
                vp->next->prev = vp->prev;      // Middle element
                }
            else
                {
                voc3dend = vp->prev;    // Delete last element
                }
            }

        vp = vp->next;

        if (dp != NULL)
            SndRecordFree(dp);          // Return memory to heap
        }
    }

///////////////////////////////////////////////
// Deletes vocs in the 3D sound queue
///////////////////////////////////////////////
void
Delete3DSounds(void)
    {
    VOC3D_INFOp vp, dp;

    vp = voc3dstart;

    while (vp)
        {
        dp = NULL;
        if (vp->deleted)
            {
            #if 0
            if (vp->FX_Ok) // Only decrement if sound ever played
                vp->vp->playing--; // Decrement instance of sound playing
            if (vp->vp->playing == 0 && vp->vp->lock > CACHE_UNLOCK_MAX)
                vp->vp->lock = CACHE_UNLOCK_MAX;
            #endif

            // b64: the original reset the player's talking state when his
            // voice's record went (a player record write, R1); the sound
            // layer's player voice is a handle the engine ends itself

            dp = vp;                    // Point to sound to be deleted
            if (vp->prev)
                {
                vp->prev->next = vp->next;
            } else
                {
                voc3dstart = vp->next;  // New first item
                if (voc3dstart)
                    voc3dstart->prev = NULL;
                }

            if (vp->next)
                {
                vp->next->prev = vp->prev;      // Middle element
                }
            else
                {
                voc3dend = vp->prev;    // Delete last element
                }
            }

        vp = vp->next;

        if (dp != NULL)
            {
            SndRecordFree(dp);          // Return memory to heap
            }
        }
    }

////////////////////////////////////////////////////////////////////////////
// Play a sound
////////////////////////////////////////////////////////////////////////////

int
RandomizeAmbientSpecials(int handle)
    {
    #define MAXRNDAMB 12
    int ambrand[] = {
        56,57,58,59,60,61,62,63,64,65,66,67
    };
    short i;

    // If ambient sound is found in the array, randomly pick a new sound
    for (i=0;i<MAXRNDAMB;i++)
        {
        if(handle == ambrand[i])
            return(ambrand[SndRandomRange(MAXRNDAMB-1)]);
        }

    return(handle); // Give back the sound, no new one was found
    }

void
DoTimedSound(VOC3D_INFOp p)
    {
    p->tics += synctics;

    if (p->tics >= p->maxtics)
        {
        if (!SndActive(p->handle))
            {
            // Check for special case ambient sounds
            p->num = RandomizeAmbientSpecials(p->num);

            // Sound was bumped from active sounds list, try to play again.
            // Don't bother if voices are already maxed out.
            if (eng_snd_voices_used() < eng_snd_voice_count())
                {
                if (p->flags & v3df_follow)
                    {
                    SndPlay(p->num, p->x, p->y, p->z, p->flags);
                    p->deleted = TRUE;  // Mark old sound for deletion
                    }
                else
                    {
                    SndPlay(p->num, &p->fx, &p->fy, &p->fz, p->flags);
                    p->deleted = TRUE;  // Mark old sound for deletion
                    }
                }
            }                           // !SndActive

        p->tics = 0;
        //while (p->tics >= p->maxtics)  // Really stupid thing to do!
        //    {
        //    p->tics -= p->maxtics;
        //    }
        }
    }

void
StopAmbientSound(void)
    {
    VOC3D_INFOp p;
    extern BOOL InMenuLevel;

    if(InMenuLevel) return;

    p = voc3dstart;

    while (p)
        {
        // kill ambient sounds if Ambient is off
        if (TEST(p->flags,v3df_ambient))
            SET(p->flags, v3df_kill);

        if (p->flags & v3df_kill)
            {
            if (SndActive(p->handle))
                SndStop(p->handle);// Make sure to stop active sounds

            p->deleted = TRUE;
            }

        p = p->next;
        }

    Delete3DSounds();
    }

void
StartAmbientSound(void)
    {
    short i,nexti;
    extern BOOL InMenuLevel;

    if(InMenuLevel) return; // Don't restart ambience if no level is active! Will crash game.

    TRAVERSE_SPRITE_STAT(headspritestat[STAT_AMBIENT], i, nexti)
        {
        SPRITEp sp = &sprite[i];

        PlaySound(sp->lotag, &sp->x, &sp->y, &sp->z, v3df_ambient | v3df_init
                | v3df_doppler | v3df_follow);
        Set3DSoundOwner(i);  // Ambient sounds need this to get sectnum for later processing
        }
    }

///////////////////////////////////////////////
// Main function to update 3D sound array
///////////////////////////////////////////////
typedef struct {
    VOC3D_INFOp p;
    short dist;
    BYTE priority;
} TVOC_INFO, *TVOC_INFOp;

void
DoUpdateSounds3D(void)
    {
    VOC3D_INFOp p;
    BOOL looping;
    int pitch = 0, pitchmax;
    short dist, angle;

    TVOC_INFO TmpVocArray[32];
    int i, slots = min((int)SIZ(TmpVocArray), eng_snd_voice_count());
    static BOOL MoveSkip8 = 0;

    if (UsingMenus) return;

    // This function is already only call 10x per sec, this widdles it down even more!
    MoveSkip8 = (MoveSkip8 + 1) & 15;

    //CON_Message("Sounds Playing = %d",FX_SoundsPlaying());

    // Zero out the temporary array
    //memset(&TmpVocArray[0],0,sizeof(TmpVocArray));
    for (i=0;i<32;i++)
        {
        TmpVocArray[i].p = NULL;
        TmpVocArray[i].dist = 0;
        TmpVocArray[i].priority = 0;
        }

    p = voc3dstart;

    while (p)
        {
        ASSERT(p->num >= 0 && p->num < DIGI_MAX);

        looping = p->vp->voc_flags & vf_loop;

//      //DSPRINTF(ds,"sound %d FX_SoundActive = %d\n,",p->num,FX_SoundActive(p->handle));
//      MONO_PRINT(ds);

        // If sprite owner is dead, kill this sound as long as it isn't ambient
        if (looping && p->owner == -1 && !TEST(p->flags,v3df_ambient))
            {
            SET(p->flags, v3df_kill);
            }

        // Is the sound slated for death? Kill it, otherwise play it.
        if (p->flags & v3df_kill)
            {
            if (SndActive(p->handle))
                SndStop(p->handle);// Make sure to stop active sounds

            //DSPRINTF(ds,"%d had v3df_kill.\n",p->num);
            //MONO_PRINT(ds);
            p->deleted = TRUE;
            }
        else
            {
            if (!SndActive(p->handle) && !looping)
                {
                if (p->flags & v3df_intermit)
                {
                    DoTimedSound(p);
                } else
                //if(p->owner == -1 && !TEST(p->flags,v3df_ambient))
                    {
                    //DSPRINTF(ds,"%d is now inactive.\n",p->num);
                    //MONO_PRINT(ds);
                    p->deleted = TRUE;
                    }
                }
            else
            if (SndActive(p->handle))
                {
                if (p->flags & v3df_follow)
                    {
                    dist = SoundDist(*p->x, *p->y, *p->z, VOC_DISTANCE(p->vp));
                    angle = SoundAngle(*p->x, *p->y);
                    }
                else
                    {
                    if (p->fx == 0 && p->fy == 0 && p->fz == 0)
                        dist = 0;
                    else
                        dist = SoundDist(p->fx, p->fy, p->fz, VOC_DISTANCE(p->vp));
                    angle = SoundAngle(p->fx, p->fy);
                    }

                    // Can the ambient sound see the player?  If not, tone it down some.
                    if ((p->vp->voc_flags & vf_loop) && p->owner != -1)
                        {
                        PLAYERp pp = Player+screenpeek;
                        SPRITEp sp = &sprite[p->owner];

                        //MONO_PRINT("Checking sound cansee");
                        if (!FAFcansee(sp->x, sp->y, sp->z, sp->sectnum,pp->posx, pp->posy, pp->posz, pp->cursectnum))
                            {
                            //MONO_PRINT("Reducing sound distance");
                            dist += ((dist/2)+(dist/4));  // Play more quietly
                            if(dist > 255) dist = 255;

                            // Special cases
                            if(p->num == 76 && TEST(p->flags,v3df_ambient))
                                {
                                dist = 255; // Cut off whipping sound, it's secret
                                }

                            }
                        }

                if (dist >= 255 && VOC_DISTANCE(p->vp) == DIST_NORMAL)
                    {
                    SndStop(p->handle);    // Make sure to stop active
                    // sounds
                    }
                else
                    {
                    // Handle Panning Left and Right
                    if (!(p->flags & v3df_dontpan))
                        SndPan3D(p->handle, angle, dist);
                    else
                        SndPan3D(p->handle, 0, dist);

                    // Handle Doppler Effects
                    #define DOPPLERMAX  400
                    if (!(p->flags & v3df_doppler) && SndActive(p->handle))
                        {
                        // b64: this voice's shift (the original summed the
                        // shifts of every voice of the pass, sw-audio.md 3.6)
                        pitch = -(dist - p->doplr_delta);

                        if (p->vp->pitch_lo != 0 && p->vp->pitch_hi != 0)
                            {
                            if (abs(p->vp->pitch_lo) > abs(p->vp->pitch_hi))
                                pitchmax = abs(p->vp->pitch_lo);
                            else
                                pitchmax = abs(p->vp->pitch_hi);

                            }
                        else
                            pitchmax = DOPPLERMAX;

                        if (pitch > pitchmax)
                            pitch = pitchmax;
                        if (pitch < -pitchmax)
                            pitch = -pitchmax;

                        p->doplr_delta = dist;  // Save new distance to
                        // struct
                        eng_snd_voice_pitch(p->handle, SndPitch(pitch));
                        }
                    }
                }
            else if (!SndActive(p->handle) && looping)
                {
                if (p->flags & v3df_follow)
                    {
                    dist = SoundDist(*p->x, *p->y, *p->z, VOC_DISTANCE(p->vp));
                    angle = SoundAngle(*p->x, *p->y);
                    }
                else
                    {
                    dist = SoundDist(p->fx, p->fy, p->fz, VOC_DISTANCE(p->vp));
                    angle = SoundAngle(p->fx, p->fy);
                    }

                // Sound was bumped from active sounds list, try to play
                // again.
                // Don't bother if voices are already maxed out.
                // Sort looping vocs in order of priority and distance
                //if (FX_SoundsPlaying() < NumVoices && dist <= 255)
                if (dist <= 255)
                    {
                        for(i=0; i<slots; i++)
                        {
                            if(p->priority >= TmpVocArray[i].priority)
                            {
                                if(!TmpVocArray[i].p || dist < TmpVocArray[i].dist)
                                {
                                    ASSERT(p->num >= 0 && p->num < DIGI_MAX);
                                    TmpVocArray[i].p = p;
                                    TmpVocArray[i].dist = dist;
                                    TmpVocArray[i].priority = p->priority;
                                    break;
                                }
                            }
                        }
                    }
                }                       // !SndActive
            }                           // if(p->flags & v3df_kill)

        p = p->next;
        }                               // while(p)

//  //DSPRINTF(ds,"Num vocs in list: %d, Sounds playing: %d\n",numelems,FX_SoundsPlaying());
//  MONO_PRINT(ds);

    // Process all the looping sounds that said they wanted to get back in
    // Only update these sounds 5x per second!  Woo hoo!, aren't we optimized now?
    //if(MoveSkip8==0)
    //    {
        for(i=0; i<slots; i++)
            {
            p = TmpVocArray[i].p;

            //if (FX_SoundsPlaying() >= NumVoices || !p) break;
            if (!p) break;

            ASSERT(p->num >= 0 && p->num < DIGI_MAX);

            // b64: the original ended the program on a looping record without
            // an owner here; sound decides nothing (R3): the record goes
            if (p->owner == -1)
                {
                p->deleted = TRUE;
                continue;
                }

            if (p->flags & v3df_follow)
                {
                Use_SoundSpriteNum = TRUE;
                SoundSpriteNum = p->owner;

                SndPlay(p->num, p->x, p->y, p->z, p->flags);
                if (SndInserted) // After a valid PlaySound, it's ok to use voc3dend
                    voc3dend->owner = p->owner; // Transfer the owner
                p->deleted = TRUE;

                Use_SoundSpriteNum = FALSE;
                SoundSpriteNum = -1;

                //MONO_PRINT("TmpVocArray playing a follow sound");
                } else
                {
                Use_SoundSpriteNum = TRUE;
                SoundSpriteNum = p->owner;

                SndPlay(p->num, &p->fx, &p->fy, &p->fz, p->flags);
                if (SndInserted)
                    voc3dend->owner = p->owner; // Transfer the owner
                p->deleted = TRUE;

                Use_SoundSpriteNum = FALSE;
                SoundSpriteNum = -1;

                //MONO_PRINT("TmpVocArray playing a non-follow sound");
                }
            }
    //    } // MoveSkip8

    // Clean out any deleted sounds now
    Delete3DSounds();
    }

//////////////////////////////////////////////////
// Terminate the sounds list
//////////////////////////////////////////////////
UNIT_CODE(gstart) void
Terminate3DSounds(void)
    {
    VOC3D_INFOp vp;

    vp = voc3dstart;

    while (vp)
        {
        SndStop(vp->handle);            // Make sure to stop active sounds
        vp->deleted = TRUE;
        vp = vp->next;
        }

    Delete3DSounds();                   // Now delete all remaining sounds
    ClearSoundLocks();
    }

//////////////////////////////////////////////////
// b64: the sound of a map start, a load and a level end (InitRunLevel's
// song and ambient sounds, the level end's StopSound; sw-audio.md 4, 6).
// A map start or a load leaves its request for the next game tick: a save
// rebuilds its base (a map start) and loads the running state back over it
// (game_load), which must not restart the music, so a load keeps the
// level's track when it already plays.
//////////////////////////////////////////////////
enum { SND_PENDING_NONE, SND_PENDING_START, SND_PENDING_LOAD };
static int SndPending;

void
SwSoundMapStart(void)
    {
    SndPending = SND_PENDING_START;
    SndLevelEnded = FALSE;
    }

void
SwSoundLoaded(void)
    {
    SndPending = SND_PENDING_LOAD;
    SndLevelEnded = FALSE;
    }

// Before a game tick: the pending start's song (level slot 0, a map outside
// the table: one of slots 4-13's tracks, drawn from the sound layer's
// generator, as the original's draw had no effect; the level's song file,
// LevelSong, without the track: InitRunLevel's) and ambient sounds.
extern char LevelSong[16];

void
SwSoundTick(void)
    {
    BOOL start = SndPending == SND_PENDING_START;

    if (SndPending == SND_PENDING_NONE)
        return;
    SndPending = SND_PENDING_NONE;
    if (start || Level != 0 || !eng_snd_music_playing())
        PlaySong(LevelSong, Level == 0 ? RedBookSong[4 + SndRandomRange(10)] : RedBookSong[Level], TRUE, start);
    if (gs.Ambient)
        StartAmbientSound();
    }

// After a game tick: the tick that finished the level stops the effects and
// plays the level end's track 3; before a boss's cutscene the music stops
// too (7.1; the cutscene's last frame starts track 3, swcut.c).
void
SwSoundLevelEnd(void)
    {
    extern BOOL ExitLevel, FinishedLevel, FinishAnim;

    if (!ExitLevel || !FinishedLevel || SndLevelEnded)
        return;
    SndLevelEnded = TRUE;
    StopFX();
    if (FinishAnim)
        StopSong();
    else
        PlaySong(NULL, 3, TRUE, TRUE);
    }

void
DumpSounds(void)
    {
    VOC3D_INFOp vp;

    vp = voc3dstart;

    while (vp)
        {
        if (TEST(vp->flags,v3df_ambient))
            sprintf(ds,"vp->num=%d, vp->owner=%d",ambarray[vp->num].diginame,vp->owner);
        else
            sprintf(ds,"vp->num=%d, vp->owner=%d",vp->num,vp->owner);
        DebugWriteString(ds);
        if (vp->owner >= 0)
            {
            SPRITEp sp = &sprite[vp->owner];
            sprintf(ds,"sp->picnum=%d, sp->hitag=%d, sp->lotag=%d, sp->owner=%d\n",sp->picnum,sp->hitag,sp->lotag,sp->owner);
            DebugWriteString(ds);
            }
        vp = vp->next;
        }
    }


//////////////////////////////////////////////////
// Set owner to check when to kill looping sounds
// Must be called immediately after PlaySound call
// since this only assigns value to last sound
// on voc list
//////////////////////////////////////////////////
void
Set3DSoundOwner(short spritenum)
{
    VOC3D_INFOp p;

//  ASSERT(p->handle != -1); // Check for bogus sounds

    p = voc3dend;
    // b64: only the record of the PlaySound just made (none when it was refused
    // before the list: the original took the list's last record then)
    if (!p || !SndInserted) return;

    // Queue up sounds with ambient flag even if they didn't play right away!
    if(p->handle != -1 || TEST(p->flags,v3df_ambient))
    {
        p->owner = spritenum;
    } else
    {
        p->deleted = TRUE;
        p->flags = v3df_kill;
    }
}

//////////////////////////////////////////////////
// Play a sound using special sprite setup
//////////////////////////////////////////////////
void
PlaySpriteSound(short spritenum, int attrib_ndx, Voc3D_Flags flags)
    {
    SPRITEp sp = &sprite[spritenum];
    USERp u = User[spritenum];

    ASSERT(u);

//  //DSPRINTF(ds,"index = %d, digi num = %d\n",attrib_ndx,u->Attrib->Sounds[attrib_ndx]);
//  MONO_PRINT(ds);
    PlaySound(u->Attrib->Sounds[attrib_ndx], &sp->x, &sp->y, &sp->z, flags);
    }

// vim:ts=4:sw=4:expandtab:
