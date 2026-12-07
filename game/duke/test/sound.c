/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-audio.md 1.4; the host's stand-in for b64/snd.h; see game/duke/LICENSE. */
/* A host sound engine for Duke's sound layer (sounds.c; include/b64/snd.h):
 * every name is a sample, 8 voices by the engine's voice rule (a free
 * voice, else the lowest priority, the oldest of equals, if not above the
 * new one, else refused), a voice plays until stopped or taken (no clock:
 * the gates hold as long as they can), songs remembered. The simulation
 * must not see any of it (R1): the oracle's hashes are kept with it on.
 * Counts: `duke-snd:` when the harness exits. --no-sound (test/host.c,
 * duke_snd_host_off): no sample directory and no songs (every request
 * plays nothing). No cutscenes on the host (no pack). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/eng.h"

void duke_snd_host_off(void);

enum { HOST_VOICES = 8 };
static int hostNoSound;
static struct { int32_t handle, priority; uint32_t age; } hostVoice[HOST_VOICES];
static uint32_t hostVoiceAge, hostPlays, hostLoops, hostRefused, hostStops, hostStopAlls, hostMoves, hostSongs;
static int32_t hostHandles, hostTrack;
static char hostSong[16];

static void hostReport(void)
{
    printf("duke-snd: plays %u (loops %u) refused %u stops %u stop-alls %u level changes %u voices now %ld"
           " songs %u (last %s)%s\n",
           (unsigned)hostPlays, (unsigned)hostLoops, (unsigned)hostRefused, (unsigned)hostStops,
           (unsigned)hostStopAlls, (unsigned)hostMoves, (long)eng_snd_voices_used(), (unsigned)hostSongs,
           hostSong[0] ? hostSong : "none", hostNoSound ? " (--no-sound)" : "");
}

__attribute__((constructor)) static void hostSoundInit(void)
{
    atexit(hostReport);
}

void duke_snd_host_off(void)
{
    hostNoSound = 1;
}

int32_t eng_snd_sample(const char *name)
{
    uint32_t h = 0;

    if (hostNoSound)
        return -1;
    while (*name)
        h = h * 31u + (uint8_t)*name++;
    return (int32_t)(h & 0x7fff);
}

int32_t eng_snd_voice_play(int32_t sample, int32_t left, int32_t right, int32_t pitch_q16, int32_t priority,
                           uint32_t flags)
{
    int k, take = -1;

    if (sample < 0)
        return -1;
    if (left < 0 || left > 255 || right < 0 || right > 255 || pitch_q16 <= 0 || priority < 0 || priority > 255)
    {
        fprintf(stderr, "duke-snd: voice arguments out of range: %ld %ld %ld %ld\n", (long)left, (long)right,
                (long)pitch_q16, (long)priority);
        exit(1);
    }
    for (k = 0; k < HOST_VOICES && take < 0; k++)
        if (!hostVoice[k].handle)
            take = k;
    if (take < 0)
    {
        int low = 0;

        for (k = 1; k < HOST_VOICES; k++)
            if (hostVoice[k].priority < hostVoice[low].priority ||
                (hostVoice[k].priority == hostVoice[low].priority && hostVoice[k].age < hostVoice[low].age))
                low = k;
        if (hostVoice[low].priority > priority)
        {
            hostRefused++;
            return -1;
        }
        take = low;
    }
    hostVoice[take].handle = ++hostHandles * HOST_VOICES + take;
    hostVoice[take].priority = priority;
    hostVoice[take].age = ++hostVoiceAge;
    hostPlays++;
    hostLoops += (flags & ENG_SND_VOICE_LOOP) != 0;
    return hostVoice[take].handle;
}

static int hostVoiceOf(int32_t handle)
{
    int k = handle >= 0 ? handle % HOST_VOICES : -1;

    return k >= 0 && hostVoice[k].handle == handle ? k : -1;
}

void eng_snd_voice_levels(int32_t handle, int32_t left, int32_t right)
{
    (void)left; (void)right;
    hostMoves += hostVoiceOf(handle) >= 0;
}

void eng_snd_voice_pitch(int32_t handle, int32_t pitch_q16)
{
    (void)pitch_q16;
    hostMoves += hostVoiceOf(handle) >= 0;
}

void eng_snd_voice_stop(int32_t handle)
{
    int k = hostVoiceOf(handle);

    if (k >= 0)
    {
        hostVoice[k].handle = 0;
        hostStops++;
    }
}

int32_t eng_snd_voice_playing(int32_t handle)
{
    return hostVoiceOf(handle) >= 0;
}

int32_t eng_snd_voices_used(void)
{
    int k, n = 0;

    for (k = 0; k < HOST_VOICES; k++)
        n += hostVoice[k].handle != 0;
    return n;
}

int32_t eng_snd_voice_count(void)
{
    return hostNoSound ? 0 : HOST_VOICES;
}

void eng_snd_stop_all(void)
{
    memset(hostVoice, 0, sizeof(hostVoice));
    hostStopAlls++;
}

void eng_snd_music_play(int32_t track, uint32_t flags)
{
    (void)flags;
    hostTrack = track > 0 && !hostNoSound ? track : 0;
}

void eng_snd_music_pause(int32_t paused)
{
    (void)paused;
}

int32_t eng_snd_music_playing(void)
{
    return hostTrack;
}

/* MIDI music (D31): every name is a song. */
int32_t eng_snd_song(const char *name, uint32_t flags)
{
    (void)flags;
    if (hostNoSound)
        return -1;
    snprintf(hostSong, sizeof(hostSong), "%s", name);
    hostSongs++;
    hostTrack = 256;
    return 0;
}

int32_t eng_cut_frames(int32_t anim)
{
    (void)anim;
    return -1;
}

int32_t eng_cut_period(int32_t anim)
{
    (void)anim;
    return -1;
}

int32_t eng_cut_start(int32_t anim, const uint16_t *hold, uint32_t skip, const uint8_t *ramp,
                      void (*cue)(int32_t frame, void *ctx), void *ctx)
{
    (void)anim; (void)hold; (void)skip; (void)ramp; (void)cue; (void)ctx;
    return -1;
}
