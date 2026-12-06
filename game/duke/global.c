/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/global.c at 55c5f95; see game/duke/LICENSE. */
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

#include "duke3d.h"

#ifdef DUKE_PC_FRONTEND
unsigned char MusicPtr[72000*2];
#endif

short global_random;
short neartagsector, neartagwall, neartagsprite;

int neartaghitdist,lockclock,max_player_health,max_armour_amount,max_ammo_amount[MAX_WEAPONS];
// JBF: gc modified to default to Atomic ed. default when using 1.3d CONs
int gc=176;

// int temp_data[MAXSPRITES][6];
// The tables marked "row" are in the game state row (dukemem.c).
struct weaponhit *hittype; // row
short *spriteq,spriteqloc,spriteqamount=64; // spriteq: row
struct animwalltype *animwall; // row
short numanimwalls;
int *animateptr[MAXANIMATES], animategoal[MAXANIMATES], animatevel[MAXANIMATES], animatecnt;
// int oanimateval[MAXANIMATES];
short animatesect[MAXANIMATES];
int *msx,*msy; // row
short (*cyclers)[6],numcyclers; // cyclers: row

#ifdef DUKE_CON_COMPILER
char fta_quotes[NUMOFFIRSTTIMEACTIVE][64];
#else
char (*fta_quotes)[64]; // row: the compiled quotes, some slots written in play
#endif

unsigned char tempbuf[2048];
unsigned char packbuf[576];
char buf[1024];     //use this for string prep

short camsprite;
short mirrorwall[64], mirrorsector[64], mirrorcnt;

int current_menu;

char betaname[80];

#ifdef DUKE_CON_COMPILER
char level_names[44][33],level_file_names[44][128];
#else
// the compiled scripts' name tables: in place in the CON image (dukecon.c)
char (*level_names)[33],(*level_file_names)[128];
#endif
int partime[44],designertime[44];
#ifdef DUKE_CON_COMPILER
char volume_names[4][33] = { "L.A. MELTDOWN", "LUNAR APOCALYPSE", "SHRAPNEL CITY", "" };
char skill_names[5][33] = { "PIECE OF CAKE", "LET'S ROCK", "COME GET SOME", "DAMN I'M GOOD", "" };
#else
char (*volume_names)[33], (*skill_names)[33];
#endif

int soundsiz[NUM_SOUNDS];

short soundps[NUM_SOUNDS],soundpe[NUM_SOUNDS],soundvo[NUM_SOUNDS];
unsigned char soundm[NUM_SOUNDS],soundpr[NUM_SOUNDS];
#ifdef DUKE_CON_COMPILER
char sounds[NUM_SOUNDS][14];
#else
char (*sounds)[14];
#endif

short title_zoom;

//fx_device device;

SAMPLE Sound[ NUM_SOUNDS ];
SOUNDOWNER SoundOwner[NUM_SOUNDS][4];

unsigned char loadfromgrouponly=0,earthquaketime;
int numplayersprites;

int fricxv,fricyv;
struct player_orig *po; // row
struct player_struct *ps; // row
struct user_defs ud;

unsigned char pus, pub;
unsigned char syncstat, syncval[MAXPLAYERS][MOVEFIFOSIZ];
int syncvalhead[MAXPLAYERS], syncvaltail, syncvaltottail;

input sync[MAXPLAYERS], loc;
#ifdef DUKE_PC_FRONTEND
input recsync[RECSYNCBUFSIZ];
#endif
int avgfvel, avgsvel, avgavel, avghorz, avgbits;


input inputfifo[MOVEFIFOSIZ][MAXPLAYERS];
#ifdef DUKE_PC_FRONTEND
input recsync[RECSYNCBUFSIZ];
#endif

int movefifosendplc;

  //Multiplayer syncing variables
short screenpeek;
int movefifoend[MAXPLAYERS];


    //Game recording variables

unsigned char playerreadyflag[MAXPLAYERS],ready2send;
unsigned char playerquitflag[MAXPLAYERS];
int vel, svel, angvel, horiz, ototalclock, respawnactortime=768, respawnitemtime=768, groupfile;

#ifdef DUKE_CON_COMPILER
int script[MAXSCRIPTSIZE+16];
#else
// the compiled script is the CON image's words, read-only (dukecon.c)
int *script;
#endif
int *scriptptr,*insptr;
int *labelcode,labelcnt;
char *label,*labeltype;
char *textptr;
int error,warning,killit_flag;
int *parsing_actor;
#ifdef DUKE_CON_COMPILER
int *actorscrptr[MAXTILES];
#endif
char *music_pointer;
#ifdef DUKE_CON_COMPILER
char actortype[MAXTILES];
#endif


unsigned char display_mirror;
char typebuf[41];
int typebuflen;

#ifdef DUKE_CON_COMPILER
char music_fn[4][11][13];
#else
char (*music_fn)[11][13];
#endif
unsigned char music_select;
#ifdef DUKE_CON_COMPILER
char env_music_fn[4][13];
#else
char (*env_music_fn)[13];
#endif
unsigned char rtsplaying;


short weaponsandammosprites[15] = {
        RPGSPRITE,
        CHAINGUNSPRITE,
        DEVISTATORAMMO,
        RPGAMMO,
        RPGAMMO,
        JETPACK,
        SHIELD,
        FIRSTAID,
        STEROIDS,
        RPGAMMO,
        RPGAMMO,
        RPGSPRITE,
        RPGAMMO,
        FREEZESPRITE,
        FREEZEAMMO
    };

int impact_damage;

        //GLOBAL.C - replace the end "my's" with this
int myx, omyx, myxvel, myy, omyy, myyvel, myz, omyz, myzvel;
short myhoriz, omyhoriz, myhorizoff, omyhorizoff;
short myang, omyang, mycursectnum, myjumpingcounter,(*frags)[MAXPLAYERS]; // frags: row

unsigned char myjumpingtoggle, myonground, myhardlanding, myreturntocenter;
signed char multiwho, multipos, multiwhat, multiflag;

int fakemovefifoplc,movefifoplc;
int myxbak[MOVEFIFOSIZ], myybak[MOVEFIFOSIZ], myzbak[MOVEFIFOSIZ];
int myhorizbak[MOVEFIFOSIZ],dukefriction = 0xcc00, show_shareware;

short myangbak[MOVEFIFOSIZ];
char myname[32];
unsigned char camerashitable,freezerhurtowner=0,lasermode=0;
unsigned char movesperpacket = 1,gamequit = 0,everyothertime;
int numfreezebounces=3,rpgblastradius,pipebombblastradius,tripbombblastradius,shrinkerblastradius,morterblastradius,bouncemineblastradius,seenineblastradius;
STATUSBARTYPE sbar;

int myminlag[MAXPLAYERS], mymaxlag, otherminlag, bufferjitter = 1;
short numclouds,clouds[128],cloudx[128],cloudy[128];
int cloudtotalclock = 0,totalmemory = 0;
int numinterpolations = 0, startofdynamicinterpolations = 0;
int *oldipos; // row
int *bakipos; // row
int **curipos; // row

int nextvoxid = 0;

