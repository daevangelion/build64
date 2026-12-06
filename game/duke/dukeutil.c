/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* The support library's fill, copy and string helpers (b64duke.h), shared by
 * the game and the CON tool. */
#include "b64duke.h"

/* pragmas.h's helpers: clearbuf fills c 32-bit words with a; clearbufbyte
 * fills c bytes with a's bytes in turn, lowest first; the copies move c
 * words or c bytes. */
void clearbuf(void *d, int32_t c, int32_t a)
{
    int32_t *p = d;

    while (c-- > 0)
        *p++ = a;
}

void clearbufbyte(void *d, int32_t c, int32_t a)
{
    uint8_t *p = d;
    int z = 0;

    while (c-- > 0)
    {
        *p++ = (uint8_t)((uint32_t)a >> (8 * z));
        z = (z + 1) & 3;
    }
}

void copybuf(const void *s, void *d, int32_t c)
{
    if (c > 0)
        memcpy(d, s, (size_t)c * 4);
}

void copybufbyte(const void *s, void *d, int32_t c)
{
    if (c > 0)
        memcpy(d, s, (size_t)c);
}

char *Bstrlwr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    return s;
}

char *Bstrupr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    return s;
}
