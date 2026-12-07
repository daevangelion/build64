/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/sounds.c at 55c5f95; see game/duke/LICENSE. */
//-------------------------------------------------------------------------
/*
Copyright (C) 1996, 2003 - 3D Realms Entertainment

This file is part of Duke Nukem 3D version 1.5 - Atomic Edition

Duke Nukem 3D is free software; you can redistribute it and/or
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

Original Source: 1996 - Todd Replogle
Prepared for public release: 03/21/2003 - Charlie Wiederhold, 3D Realms
Modifications for JonoF's port by Jonathon Fowler (jf@jonof.id.au)
*/
//-------------------------------------------------------------------------

//#include <conio.h>
#include <stdio.h>
#include <string.h>
#include "duke3d.h"
#include "b64/in.h"

#ifdef RENDERTYPEWIN
#include "winlayer.h"
#endif

#define LOUDESTVOLUME 150

int backflag,numenvsnds;


#ifdef DUKE_PC_FRONTEND
/* The PC's sound and music devices: none on build64 (FXDevice and
 * MusicDevice -1, stubs.c), the state the simulation reads is the one the
 * oracle's "no devices" run keeps (DOF 1). Playback is the engine's. */
/*
===================
=
= SoundStartup
=
===================
*/

void SoundStartup( void )
{
   int32 status;
    int fxdevicetype;
    void * initdata = 0;

   // if they chose None lets return
    if (FXDevice < 0) {
        return;
    } else if (FXDevice == 0) {
        fxdevicetype = ASS_AutoDetect;
    } else {
        fxdevicetype = FXDevice - 1;
    }
    
    #ifdef RENDERTYPEWIN
    initdata = (void *) win_gethwnd();
    #endif

   status = FX_Init( fxdevicetype, NumVoices, &NumChannels, &NumBits, &MixRate, initdata );
   if ( status == FX_Ok ) {
      FX_SetVolume( FXVolume );
      FX_SetReverseStereo(ReverseStereo);
	  status = FX_SetCallBack( testcallback );
  }

   if ( status != FX_Ok ) {
	  sprintf(buf, "Sound startup error: %s", FX_ErrorString( FX_Error ));
	  gameexit(buf);
   }
	
	FXDevice = 0;
}

/*
===================
=
= SoundShutdown
=
===================
*/

void SoundShutdown( void )
{
   int32 status;

   // if they chose None lets return
   if (FXDevice < 0)
      return;
   
   if (MusicVoice >= 0) {
      MusicShutdown();
   }

   status = FX_Shutdown();
   if ( status != FX_Ok ) {
	  sprintf(buf, "Sound shutdown error: %s", FX_ErrorString( FX_Error ));
      gameexit(buf);
   }
}

/*
===================
=
= MusicStartup
=
===================
*/

void MusicStartup( void )
   {
   int32 status;
   int musicdevicetype;

   // if they chose None lets return
   if (MusicDevice < 0) {
      return;
   } else if (MusicDevice == 0) {
      musicdevicetype = ASS_AutoDetect;
   } else {
      musicdevicetype = MusicDevice - 1;
   }
   
   status = MUSIC_Init( musicdevicetype, MusicParams );

   if ( status == MUSIC_Ok )
      {
      MUSIC_SetVolume( MusicVolume );
      }
   else
   {
      buildprintf("Couldn't find selected sound card, or, error w/ sound card itself.\n");

      SoundShutdown();
      uninittimer();
      uninitengine();
      CONTROL_Shutdown();
      CONFIG_WriteSetup();
      KB_Shutdown();
      uninitgroupfile();
      //unlink("duke3d.tmp");
      exit(-1);
   }
}

/*
===================
=
= MusicShutdown
=
===================
*/

void MusicShutdown( void )
   {
   int32 status;

   // if they chose None lets return
   if (MusicDevice < 0)
      return;
   
   stopmusic();
   
   status = MUSIC_Shutdown();
   if ( status != MUSIC_Ok )
      {
      Error( MUSIC_ErrorString( MUSIC_ErrorCode ));
      }
   }
#endif /* DUKE_PC_FRONTEND */

////////////////////////////////////////////////////////////////////////////
// b64: the sound layer on b64/snd.h (docs/specs/duke-audio.md).
//
// R1: the simulation never reads playback. Every question it asks gets the
// oracle's answer with no device and the sound switch off (1.1): a request
// returns -1, Sound[] and SoundOwner[] are never written (no voice, every
// owner slot sprite 0, so `ifnosounds` answers as 1.1), the voice counts
// read 0, FX_VoiceAvailable yes (stubs.c), SoundToggle and MusicToggle 0.
// What plays is the sound layer's: the 3D voices' records below, the fall
// screams, the R2 gates, the ambient restarts and the music, all outside
// the game state row (not hashed, not saved). The layer draws its pitches
// from its own generator, never krand or the C library's.
//
// R2 gates (1.4): the simulation asks "is it playing?" right before the
// request it gates (`if (!isspritemakingsound(i, n)) spritesound(n, i)`,
// `if (!issoundplaying(n, 1)) ...`); the answer is always "no", so the
// request always follows. The question arms the gate and the request that
// follows it (same number) is dropped while the gate's voice plays. The
// script's stopsound (`if (isspritemakingsound(...)) stopspritesound(...)`,
// whose stop never follows) and the hostage's `ifnosounds soundonce` are
// told apart by the script word the question is asked from.
////////////////////////////////////////////////////////////////////////////

// The 3D voices (3.5 counts them per number; listener voices are not
// counted and not kept): at most one record per engine voice.
#define SND_RECORDS 32
typedef struct
{
    int32_t handle;                     // -1: free
    uint32_t seq;                       // start order
    int16_t num, owner;
} SND_REC;

static SND_REC SndRec[SND_RECORDS];
static uint32_t SndSeq, SndSeed = 1;
static int16_t SndSample[NUM_SOUNDS];   // the entry's sample, -1 none
static int32_t SndScream[MAXPLAYERS];   // the fall scream's voice (1.4)
static unsigned char SndReady, SndLevelEnded;

enum { SND_GATE_NONE, SND_GATE_SPRITE, SND_GATE_NUMBER, SND_GATE_ANY };
static struct { unsigned char kind; int16_t owner, num; } SndGate;

// The script's opcodes the gates are told apart by (gamedef.c parse).
enum { CON_SOUNDONCE = 87, CON_STOPSOUND = 89, CON_IFNOSOUNDS = 109 };

// 65536 x 2^(4k / 1200) - 65536, k = 0..299: one octave in the mixer's
// 4-cent steps (3.4)
static const uint16_t SndOctave[300] =
    {
    0, 152, 304, 456, 608, 761, 915, 1069, 1223, 1377, 1532, 1687,
    1842, 1998, 2155, 2311, 2468, 2625, 2783, 2941, 3099, 3258, 3417, 3577,
    3737, 3897, 4058, 4219, 4380, 4542, 4704, 4866, 5029, 5192, 5356, 5520,
    5684, 5849, 6014, 6180, 6346, 6512, 6678, 6845, 7013, 7181, 7349, 7518,
    7687, 7856, 8026, 8196, 8366, 8537, 8709, 8880, 9053, 9225, 9398, 9571,
    9745, 9919, 10094, 10269, 10444, 10620, 10796, 10973, 11150, 11327, 11505, 11683,
    11862, 12041, 12220, 12400, 12580, 12761, 12942, 13123, 13305, 13488, 13671, 13854,
    14037, 14222, 14406, 14591, 14776, 14962, 15148, 15335, 15522, 15709, 15897, 16086,
    16275, 16464, 16654, 16844, 17034, 17225, 17417, 17609, 17801, 17994, 18187, 18380,
    18575, 18769, 18964, 19160, 19356, 19552, 19749, 19946, 20144, 20342, 20541, 20740,
    20939, 21139, 21340, 21541, 21742, 21944, 22146, 22349, 22553, 22756, 22961, 23165,
    23370, 23576, 23782, 23989, 24196, 24403, 24612, 24820, 25029, 25239, 25449, 25659,
    25870, 26081, 26293, 26506, 26719, 26932, 27146, 27360, 27575, 27791, 28006, 28223,
    28440, 28657, 28875, 29093, 29312, 29532, 29752, 29972, 30193, 30414, 30636, 30859,
    31082, 31305, 31529, 31754, 31979, 32204, 32430, 32657, 32884, 33112, 33340, 33569,
    33798, 34028, 34258, 34489, 34720, 34952, 35185, 35418, 35651, 35885, 36120, 36355,
    36591, 36827, 37064, 37301, 37539, 37777, 38016, 38256, 38496, 38737, 38978, 39220,
    39462, 39705, 39948, 40192, 40437, 40682, 40928, 41174, 41421, 41668, 41916, 42165,
    42414, 42663, 42914, 43165, 43416, 43668, 43921, 44174, 44428, 44682, 44937, 45192,
    45449, 45705, 45963, 46221, 46479, 46738, 46998, 47258, 47519, 47781, 48043, 48305,
    48569, 48833, 49097, 49362, 49628, 49895, 50162, 50429, 50698, 50966, 51236, 51506,
    51777, 52048, 52320, 52593, 52866, 53140, 53414, 53690, 53965, 54242, 54519, 54796,
    55075, 55354, 55633, 55914, 56195, 56476, 56759, 57041, 57325, 57609, 57894, 58179,
    58466, 58753, 59040, 59328, 59617, 59906, 60197, 60488, 60779, 61071, 61364, 61658,
    61952, 62247, 62542, 62839, 63136, 63433, 63731, 64031, 64330, 64631, 64932, 65234,
    };

// The entries' samples by file name (2.2: an absent file plays nothing),
// once, after the CON image is read: at the first map start's stop-all
// (enterlevel), outside a tick.
static void SndBoot(void)
{
    int n;

    for (n = 0; n < NUM_SOUNDS; n++)
        SndSample[n] = sounds[n][0] ? (int16_t)eng_snd_sample(sounds[n]) : -1;
    for (n = 0; n < SND_RECORDS; n++)
        SndRec[n].handle = -1;
    for (n = 0; n < MAXPLAYERS; n++)
        SndScream[n] = -1;
    SndReady = 1;
}

// The layer's generator (the original drew the C library's).
static int SndRandom(int range)
{
    SndSeed = SndSeed * 1103515245u + 12345u;
    return range > 0 ? (int)((SndSeed >> 16) % (uint32_t)range) : 0;
}

// A request's pitch in cents (3.4): low + r mod (high - low), or high + r
// mod (low - high) when high is below low.
static int SndPitchOf(int num)
{
    int lo = soundps[num], hi = soundpe[num], j = klabs(hi - lo);

    if (j == 0)
        return lo;
    return (lo < hi ? lo : hi) + SndRandom(j);
}

// 2^(q / 1200) in 16.16, q the pitch rounded down to 4 cents (3.4).
static int32_t SndPitchQ16(int cents)
{
    int k = cents >> 2, oct = k >= 0 ? k / 300 : -((299 - k) / 300);
    int32_t q;

    if (oct < -4)
        oct = -4;
    if (oct > 4)
        oct = 4;
    k -= oct * 300;
    if (k < 0)
        k = 0;
    if (k > 299)
        k = 299;
    q = 65536 + SndOctave[k];
    return oct >= 0 ? q << oct : q >> -oct;
}

// The mixer's levels for pan position a (0..31) and distance index v
// (0..255): the near channel at L, the far one down to 0 at a quarter turn
// (3.3, as sw-audio.md 3.3); the user's stereo flip swaps them.
static void SndLevels(int a, int v, int32_t *left, int32_t *right)
{
    int s = (v < 0 ? 0 : v > 255 ? 255 : v) >> 2;
    int32_t L = 255 * (63 - s) / 63, l, r;

    a &= 31;
    if (a <= 8)
        r = L, l = L - L * a / 8;
    else if (a <= 16)
        r = L, l = L - L * (16 - a) / 8;
    else if (a <= 24)
        l = L, r = L - L * (a - 16) / 8;
    else
        l = L, r = L - L * (32 - a) / 8;
    if (ReverseStereo)
        *left = r, *right = l;
    else
        *left = l, *right = r;
}

static int SndLive(SND_REC *r)
{
    if (r->handle >= 0 && !eng_snd_voice_playing(r->handle))
        r->handle = -1;
    return r->handle >= 0;
}

static void SndStop(SND_REC *r)
{
    if (r && r->handle >= 0)
    {
        eng_snd_voice_stop(r->handle);
        r->handle = -1;
    }
}

// Live 3D voices of number num.
static int SndCount(int num)
{
    int k, n = 0;

    for (k = 0; k < SND_RECORDS; k++)
        if (SndRec[k].num == num && SndLive(&SndRec[k]))
            n++;
    return n;
}

// Number num's latest (or oldest) live 3D voice of owner `owner` (-1: any
// owner), NULL for none.
static SND_REC *SndFind(int num, int owner, int latest)
{
    SND_REC *best = NULL;
    int k;

    for (k = 0; k < SND_RECORDS; k++)
    {
        SND_REC *r = &SndRec[k];

        if (r->num != num || (owner >= 0 && r->owner != owner) || !SndLive(r))
            continue;
        if (!best || (latest ? r->seq > best->seq : r->seq < best->seq))
            best = r;
    }
    return best;
}

// 1 while sprite i has a 3D voice of num (num < 0: of any number).
static int SndOwns(int i, int num)
{
    int k;

    for (k = 0; k < SND_RECORDS; k++)
        if (SndRec[k].owner == i && (num < 0 || SndRec[k].num == num) && SndLive(&SndRec[k]))
            return 1;
    return 0;
}

// 1 while a Duke voice (flag 4) plays as a 3D voice (3.5).
static int SndDukeTalks(void)
{
    int k;

    for (k = 0; k < SND_RECORDS; k++)
        if ((soundm[SndRec[k].num] & 4) && SndLive(&SndRec[k]))
            return 1;
    return 0;
}

static void SndKeep(int32_t handle, int num, int owner)
{
    int k;

    for (k = 0; k < SND_RECORDS; k++)
        if (!SndLive(&SndRec[k]))
        {
            SndRec[k].handle = handle;
            SndRec[k].seq = ++SndSeq;
            SndRec[k].num = (int16_t)num;
            SndRec[k].owner = (int16_t)owner;
            return;
        }
    eng_snd_voice_stop(handle);         // more voices than records: not kept
}

// The listener (3.2): the view player at its previous tick's position, its
// angle plus look angle; the upkeep hears from a viewed camera.
typedef struct { int32_t x, y, z, ang; int16_t sect; } SND_EAR;

static void SndEar(SND_EAR *e, int camera)
{
    if (camera && ud.camerasprite >= 0 && ud.camerasprite < MAXSPRITES)
    {
        spritetype *c = &sprite[ud.camerasprite];

        e->x = c->x, e->y = c->y, e->z = c->z, e->sect = c->sectnum, e->ang = c->ang;
    }
    else
    {
        struct player_struct *p = &ps[screenpeek];

        e->x = p->oposx, e->y = p->oposy, e->z = p->oposz, e->sect = p->cursectnum;
        e->ang = p->ang + p->look_ang;
    }
}

// The line of sight 24 x 256 above both ends (3.2 step 3); a sector
// outside the map sees nothing, as cansee answers, without asking it.
static int SndSees(const SND_EAR *e, int32_t x, int32_t y, int32_t z, int16_t sect)
{
    if (e->sect < 0 || e->sect >= numsectors || sect < 0 || sect >= numsectors)
        return 0;
    return cansee(e->x, e->y, e->z - (24 << 8), e->sect, x, y, z - (24 << 8), sect) != 0;
}

// Entry num from owner i at (x, y, z), heard at e: the distance index v
// (3.2, 105 at the loudest) and the pan position *a (3.3); -1 when out of
// range (refused, or stopped by the upkeep).
static int SndPlace(int num, int i, int32_t x, int32_t y, int32_t z, const SND_EAR *e, int *a)
{
    spritetype *s = &sprite[i];
    int fx = s->picnum == MUSICANDSFX;
    int32_t d = FindDistance3D(e->x - x, e->y - y, (e->z - z) >> 4);

    if (fx && (soundm[num] & 16) == 0 && s->lotag < 999 && (unsigned)s->sectnum < (unsigned)numsectors &&
        (sector[s->sectnum].lotag & 0xff) < 9 && s->hitag + 1 != 0)
        d = divscale14(d, s->hitag + 1);
    d += soundvo[num];
    if (d < 0)
        d = 0;
    if (d && !fx && !SndSees(e, x, y, z, s->sectnum))
        d += d >> 5;
    if (num == PIPEBOMB_EXPLODE || num == LASERTRIP_EXPLODE || num == RPG_EXPLODE)
    {
        if (d > 6144)
            d = 6144;
    }
    else if (d > 31444 && !fx)
        return -1;
    if (s->picnum == APLAYER && s->yvel == screenpeek)
        *a = 0, d = 0;
    else
        *a = ((2048 + e->ang - getangle(e->x - x, e->y - y)) & 2047) >> 6;
    if (soundm[num] & 16)
        d = 0;
    if (d < ((255 - LOUDESTVOLUME) << 6))
        d = (255 - LOUDESTVOLUME) << 6;
    return d >> 6;
}

// A listener request (3.1): centred at the loudest 3D level, the entry's
// pitch and priority; a looping entry loops.
static void SndListener(int num)
{
    int32_t l, r;

    if (num < 0 || num >= NUM_SOUNDS)
        return;
    if (!SndReady)
        SndBoot();
    if ((VoiceToggle == 0 && (soundm[num] & 4)) || ((soundm[num] & 8) && ud.lockout) || SndSample[num] < 0)
        return;
    SndLevels(0, 255 - LOUDESTVOLUME, &l, &r);
    eng_snd_voice_play(SndSample[num], l, r, SndPitchQ16(SndPitchOf(num)), soundpr[num],
        (soundm[num] & 1) ? ENG_SND_VOICE_LOOP : 0);
}

// A 3D request (3.1-3.5) of sprite i at (x, y, z), past the R2 gate.
static void SndPlay3D(int num, int i, int32_t x, int32_t y, int32_t z)
{
    struct player_struct *view = &ps[screenpeek];
    spritetype *s = &sprite[i];
    SND_EAR e;
    SND_REC *old;
    int v, a, pitch, under;
    int32_t l, r, h;

    if ((soundm[num] & 8) && ud.lockout)
        return;
    if (SndCount(num) > 3)
        return;
    if ((ps[myconnectindex].timebeforeexit > 0 && ps[myconnectindex].timebeforeexit <= 26 * 3) ||
        (ps[myconnectindex].gm & MODE_MENU))
        return;
    if (soundm[num] & 128)
    {
        SndListener(num);
        return;
    }
    if (soundm[num] & 4)
    {
        if (VoiceToggle == 0 || (ud.multimode > 1 && s->picnum == APLAYER && s->yvel != screenpeek && ud.coop != 1))
            return;
        if (SndDukeTalks())
            return;
    }
    SndEar(&e, 0);
    pitch = SndPitchOf(num);
    under = (unsigned)view->cursectnum < (unsigned)numsectors && sector[view->cursectnum].lotag == 2;
    v = SndPlace(num, i, x, y, z, &e, &a);
    if (v < 0)
        return;
    if (num == PIPEBOMB_EXPLODE || num == LASERTRIP_EXPLODE || num == RPG_EXPLODE)
    {
        if (under)
            pitch -= 1024;
    }
    else if (under && (soundm[num] & 4) == 0)
        pitch = -768;
    // a playing number's latest voice gives way (3.5)
    if (s->picnum != MUSICANDSFX && (old = SndFind(num, -1, 0)) != NULL)
    {
        if (old->owner == i || SndCount(num) > 1 || (badguy(s) && s->extra <= 0))
            SndStop(SndFind(num, -1, 1));
    }
    if ((soundm[num] & 1) && SndCount(num) > 0)
        return;
    if (SndSample[num] < 0)
        return;
    SndLevels(a, v, &l, &r);
    h = eng_snd_voice_play(SndSample[num], l, r, SndPitchQ16(pitch), soundpr[num],
        (soundm[num] & 1) ? ENG_SND_VOICE_LOOP : 0);
    if (h < 0)
        return;
    SndKeep(h, num, i);
    if (num == DUKE_SCREAM && s->picnum == APLAYER && (unsigned)s->yvel < MAXPLAYERS)
        SndScream[s->yvel] = h;
}

// A 3D request from the simulation: the gate its question armed (R2), then
// the request.
static void SndRequest3D(int num, int i, int32_t x, int32_t y, int32_t z)
{
    unsigned char kind = SndGate.kind;
    int owner = SndGate.owner;

    SndGate.kind = SND_GATE_NONE;
    if (num < 0 || num >= NUM_SOUNDS || i < 0 || i >= MAXSPRITES)
        return;
    if (!SndReady)
        SndBoot();
    if (kind != SND_GATE_NONE && SndGate.num == num)
    {
        if (kind == SND_GATE_SPRITE && owner == i && SndOwns(i, num))
            return;
        if (kind == SND_GATE_ANY && owner == i && SndOwns(i, -1))
            return;
        if (kind == SND_GATE_NUMBER && SndCount(num) >= (num == POOLBALLHIT ? 2 : 1))
            return;
    }
    SndPlay3D(num, i, x, y, z);
}

// The question "is sprite i making sound num?" (R2): arms the gate of the
// request that follows it, or is the script's stopsound, which stops the
// number's latest voice if the sprite owns one (1.4).
static void SndAskSprite(int i, int num)
{
    SndGate.kind = SND_GATE_SPRITE;
    SndGate.owner = (int16_t)i;
    SndGate.num = (int16_t)num;
    if (num < 0 || num >= NUM_SOUNDS || !insptr || (uintptr_t)insptr < (uintptr_t)(script + 3) || insptr[0] != num)
        return;
    if (insptr[-1] == CON_STOPSOUND)
    {
        SndGate.kind = SND_GATE_NONE;
        if (SndReady && SndOwns(i, num))
            SndStop(SndFind(num, -1, 1));
    }
    else if (insptr[-1] == CON_SOUNDONCE && insptr[-3] == CON_IFNOSOUNDS)
        SndGate.kind = SND_GATE_ANY;
}

// Every effect voice stops (3.7); the music goes on.
static void SndStopAll(void)
{
    int k;

    eng_snd_stop_all();
    for (k = 0; k < SND_RECORDS; k++)
        SndRec[k].handle = -1;
    for (k = 0; k < MAXPLAYERS; k++)
        SndScream[k] = -1;
}

// The upkeep (3.7): every 3D voice re-panned from its owner; out of range,
// stopped. A deleted owner's loop stops (3.6, the spec's proposal); its
// one-shot keeps its last pan.
static void SndUpkeep(void)
{
    SND_EAR e;
    int k, v, a;
    int32_t l, r;

    SndGate.kind = SND_GATE_NONE;
    if (!SndReady)
        return;
    SndEar(&e, 1);
    for (k = 0; k < SND_RECORDS; k++)
    {
        SND_REC *rec = &SndRec[k];
        spritetype *s;

        if (!SndLive(rec))
            continue;
        s = &sprite[rec->owner];
        if (s->statnum >= MAXSTATUS)
        {
            if (soundm[rec->num] & 1)
                SndStop(rec);
            continue;
        }
        v = SndPlace(rec->num, rec->owner, s->x, s->y, s->z, &e, &a);
        if (v < 0)
        {
            SndStop(rec);
            continue;
        }
        SndLevels(a, v, &l, &r);
        eng_snd_voice_levels(rec->handle, l, r);
    }
}

void duke_snd_tick(void)
{
    int p, j;

    SndGate.kind = SND_GATE_NONE;
    if (!SndReady)
        SndBoot();
    // the fall scream stops on landing, dying and the jetpack (1.4)
    for (p = connecthead; p >= 0; p = connectpoint2[p])
        if (SndScream[p] >= 0 && (ps[p].falling_counter == 0 || ps[p].jetpack_on || ps[p].i < 0 ||
            sprite[ps[p].i].extra <= 0 || !eng_snd_voice_playing(SndScream[p])))
        {
            eng_snd_voice_stop(SndScream[p]);
            SndScream[p] = -1;
        }
    // an ambient that is on and lost its voice plays again (4.2: sectors
    // of lotag below 3; the actor's own test of movefx)
    if (AmbienceToggle)
        for (j = headspritestat[11]; j >= 0; j = nextspritestat[j])
        {
            spritetype *s = &sprite[j];
            int n = s->lotag;

            if (s->picnum != MUSICANDSFX || n <= 0 || n >= 999 || n >= NUM_SOUNDS || (soundm[n] & 2) == 0 ||
                hittype[j].temp_data[0] != 1 || (unsigned)s->sectnum >= (unsigned)numsectors ||
                (unsigned)sector[s->sectnum].lotag >= 3 || sector[s->sectnum].floorz == sector[s->sectnum].ceilingz ||
                SndOwns(j, n))
                continue;
            SndPlay3D(n, j, s->x, s->y, s->z);
        }
    // the level's end (6.2): effects and the song stop; the statistics
    // screen's BONUSMUSIC loops until the next level's start stops it. An
    // episode's end goes on with its cutscenes (game_cutscene).
    if (ps[myconnectindex].gm & MODE_EOL)
    {
        if (!SndLevelEnded)
        {
            SndLevelEnded = 1;
            SndStopAll();
            if (!ud.eog)
            {
                stopmusic();
                SndListener(BONUSMUSIC);
            }
        }
    }
    else
        SndLevelEnded = 0;
}

int FX_StopAllSounds()
{
    if (!SndReady)
        SndBoot();
    SndStopAll();
    return FX_Ok;
}

void MusicPause( int onf )
{
    eng_snd_music_pause(onf ? 1 : 0);
}

unsigned char menunum=0;

void intomenusounds(void)
{
    short menusnds[] =
    {
        LASERTRIP_EXPLODE,
        DUKE_GRUNT,
        DUKE_LAND_HURT,
        CHAINGUN_FIRE,
        SQUISHED,
        KICK_HIT,
        PISTOL_RICOCHET,
        PISTOL_BODYHIT,
        PISTOL_FIRE,
        SHOTGUN_FIRE,
        BOS1_WALK,
        RPG_EXPLODE,
        PIPEBOMB_BOUNCE,
        PIPEBOMB_EXPLODE,
        NITEVISION_ONOFF,
        RPG_SHOOT,
        SELECT_WEAPON
    };
    sound(menusnds[menunum++]);
    menunum %= 17;
}

// b64: music is the cart's MIDI songs by name (6.2, eng_snd_song): a start
// stops the playing song and starts the named one from its beginning,
// looping. The PC's OGG and MIDI file paths are gone; the music switch
// stays 0 (1.1): the player's music option is the engine's music volume.
void playmusic(char *fn)
{
    stopmusic();
    if (fn && fn[0])
        eng_snd_song(fn, ENG_SND_MUSIC_LOOP | ENG_SND_MUSIC_RESTART);
}

void stopmusic(void)
{
    eng_snd_music_play(0, 0);
}

// R1: the oracle's answer (no device): -1, nothing kept in the game state;
// the sound layer plays it.
int xyzsound(short num,short i,int x,int y,int z)
{
    SndRequest3D(num, i, x, y, z);
    return -1;
}

void sound(short num)
{
    SndListener(num);
}

int spritesound(unsigned short num, short i)
{
    if(num >= NUM_SOUNDS) return -1;
    return xyzsound(num,i,SX,SY,SZ);
}

void stopspritesound(short num, short i)
{
	(void)i;
	stopsound(num);
}

void stopsound(short num)
{
    if (SndReady && num >= 0 && num < NUM_SOUNDS)
        SndStop(SndFind(num, -1, 1));
}

void stopenvsound(short num,short i)
{
    if (SndReady && num >= 0 && num < NUM_SOUNDS)
        SndStop(SndFind(num, i, 0));
}

void pan3dsound(void)
{
    numenvsnds = 0;
    SndUpkeep();
}

// R1 (1.1): no voice is ever kept in the game, so the original's per-number
// voice counts and owners (Sound[], SoundOwner[]) stay zero and are gone:
// "is it making a sound" and "is it playing" answer no, after the gate.
int isspritemakingsound(short i, int num)
{
	SndAskSprite(i, num);
	return 0;
}

// xyz: 0 - sound(), 1 - xyzsound(), 2 - either
int issoundplaying(int num, int xyz)
{
    if (xyz == 1) {
        // R2: the number's gate (1.4)
        SndGate.kind = SND_GATE_NUMBER;
        SndGate.owner = -1;
        SndGate.num = (int16_t)num;
    }
    return 0;
}

////////////////////////////////////////////////////////////////////////////
// b64: the eleven animations (docs/specs/duke-audio.md 7, N9's order). The
// engine's player (b64/snd.h eng_cut_*) shows the cook's frames; the game
// gives the holds (frame k at k x h, no final hold), the cues as listener
// sounds and the skip buttons (any).
////////////////////////////////////////////////////////////////////////////

#define CUT_FRAMES 256
typedef struct { int16_t frame, num; } DUKE_CUE;   // num -1: every effect stops

static const DUKE_CUE CueLogo[] = {{0, FLY_BY}, {18, PIPEBOMB_EXPLODE}, {-1, 0}};
static const DUKE_CUE CueCineov2[] = {{0, WIND_AMBIENCE}, {25, ENDSEQVOL2SND1}, {35, ENDSEQVOL2SND2},
    {53, THUD}, {61, ENDSEQVOL2SND3}, {74, ENDSEQVOL2SND4}, {80, ENDSEQVOL2SND5}, {114, ENDSEQVOL2SND6},
    {123, ENDSEQVOL2SND7}, {-1, 0}};
static const DUKE_CUE CueCineov3[] = {{0, WIND_REPEAT}, {97, DUKE_GRUNT}, {101, THUD}, {101, SQUISHED},
    {123, ENDSEQVOL3SND3}, {133, ENDSEQVOL3SND2}, {157, PIPEBOMB_EXPLODE}, {-1, 0}};
static const DUKE_CUE CueRadlogo[] = {{0, WIND_REPEAT}, {-1, 0}};
static const DUKE_CUE CueNone[] = {{-1, 0}};
static const DUKE_CUE CueVol41a[] = {{0, INTRO4_1}, {6, INTRO4_3}, {11, INTRO4_2}, {25, INTRO4_4}, {-1, 0}};
static const DUKE_CUE CueVol42a[] = {{0, INTRO4_B}, {11, SHORT_CIRCUIT}, {17, INTRO4_5}, {33, SHORT_CIRCUIT}, {-1, 0}};
static const DUKE_CUE CueVol43a[] = {{9, INTRO4_6}, {-1, 0}};
static const DUKE_CUE CueVol4e1[] = {{2, DUKE_UNDERWATER}, {34, VOL4ENDSND1}, {-1, 0}};
static const DUKE_CUE CueVol4e2[] = {{10, DUKE_UNDERWATER}, {19, VOL4ENDSND1}, {38, VOL4ENDSND2}, {49, -1}, {-1, 0}};
static const DUKE_CUE CueVol4e3[] = {{0, BOSS4_DEADSPEECH}, {39, VOL4ENDSND1}, {39, DUKE_UNDERWATER}, {49, BIGBANG},
    {-1, 0}};

// Per animation: the hold h in 1/120 s (7.2; the cook's period when the row
// has one), refused with the parental lock (7.1), the cues.
static const struct { unsigned char hold, lock; const DUKE_CUE *cue; } DukeCut[] =
    {
    {9, 0, CueLogo}, {18, 1, CueCineov2}, {10, 1, CueCineov3}, {10, 0, CueRadlogo}, {10, 0, CueNone},
    {14, 1, CueVol41a}, {18, 1, CueVol42a}, {10, 1, CueVol43a}, {10, 1, CueVol4e1}, {14, 1, CueVol4e2},
    {10, 1, CueVol4e3},
    };

static uint16_t CutHold[CUT_FRAMES];
static int32_t CutAnim;

// Frame k is decoded at its time: its cues.
static void CutCue(int32_t frame, void *ctx)
{
    const DUKE_CUE *c;

    (void)ctx;
    for (c = DukeCut[CutAnim].cue; c->frame >= 0; c++)
        if (c->frame == frame)
        {
            if (c->num < 0)
                SndStopAll();
            else
                SndListener(c->num);
        }
}

int32_t game_cutscene(int32_t anim)
{
    int32_t k, frames, hold;

    if (anim < 0 || anim >= (int32_t)(sizeof(DukeCut) / sizeof(DukeCut[0])))
        return -1;
    if (DukeCut[anim].lock && ud.lockout)
        return -1;
    frames = eng_cut_frames(anim);
    if (frames <= 0 || frames > CUT_FRAMES)
        return -1;
    hold = eng_cut_period(anim);
    if (hold <= 0)
        hold = DukeCut[anim].hold;
    for (k = 0; k < frames; k++)
        CutHold[k] = (uint16_t)(k < frames - 1 ? hold : 0);
    switch (anim)
    {
    case 1: case 2: case 8:            // episodes 2-4 end: the song stops first (6.2)
        stopmusic();
        break;
    case 5:                             // episode 4's intro: BRIEFING (6.2)
        playmusic(&env_music_fn[1][0]);
        break;
    }
    CutAnim = anim;
    return eng_cut_start(anim, CutHold, B64_PAD_A | B64_PAD_B | B64_PAD_Z | B64_PAD_START | B64_PAD_UP |
        B64_PAD_DOWN | B64_PAD_LEFT | B64_PAD_RIGHT | B64_PAD_L | B64_PAD_R | B64_PAD_C_UP | B64_PAD_C_DOWN |
        B64_PAD_C_LEFT | B64_PAD_C_RIGHT, NULL, CutCue, NULL) ? -1 : 0;
}

// What follows an animation (7.1): the title song after the logo, the
// explosion after episode 2's, effects stopped after episode 3's, the
// intro's last and the team picture, GRABBAG's loop on the thanks screen.
void game_cutscene_end(int32_t anim)
{
    switch (anim)
    {
    case 0:
        playmusic(&env_music_fn[0][0]);
        break;
    case 1:
        SndListener(PIPEBOMB_EXPLODE);
        break;
    case 2: case 4: case 7:
        SndStopAll();
        break;
    case 10:
        SndStopAll();
        SndListener(ENDSEQVOL3SND4);
        break;
    }
}
