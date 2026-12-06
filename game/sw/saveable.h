/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/saveable.h at befcdd0; see game/sw/LICENSE. */
//-------------------------------------------------------------------------
/*
 Copyright (C) 2005 Jonathon Fowler <jf@jonof.id.au>

 This file is part of JFShadowWarrior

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
 */
//-------------------------------------------------------------------------

#ifndef SAVEABLE_H
#define SAVEABLE_H

#include "swunit.h"

typedef void (* saveable_code)(void);

// b64: 6 bytes an entry (the registry is code unit gsave's, whose pages
// count against the pause; every entry is under 64 KiB, SAVE_DATA checks)
typedef struct __attribute__((packed)) {
	void *base;
	unsigned short size;
} saveable_data;

typedef struct {
	const saveable_code *code;
	unsigned int numcode;

	const saveable_data *data;
	unsigned int numdata;
} saveable_module;

#define SAVE_CODE(s) (saveable_code)s
#define SAVE_DATA(s) { (void*)&s, sizeof(s) + 0 * sizeof(char[sizeof(s) < 65536 ? 1 : -1]) }

/* b64: the registry is read only by the save (swsave.c), so its tables
 * are code unit gsave's read-only data, loaded only while a save is
 * written or read (swunit.h). They name only what the cart links: an entry
 * of a function or table nothing else reaches would link it (and the map
 * start's units cannot be named from another unit). */
#define SAVEABLE_RODATA UNIT_RODATA(gsave)

#define NUM_SAVEABLE_ITEMS(x) (sizeof(x)/sizeof(x[0]))

typedef struct {
	unsigned int module;
	unsigned int index;
} savedcodesym;

typedef struct {
	unsigned int module;
	unsigned int index;
	unsigned int offset;
} saveddatasym;

int Saveable_FindCodeSym(saveable_code ptr, savedcodesym *sym);
int Saveable_FindDataSym(void *ptr, saveddatasym *sym);

int Saveable_RestoreCodeSym(savedcodesym *sym, void (**ptr)(void));
int Saveable_RestoreDataSym(saveddatasym *sym, void **ptr);

/* b64: the registry's fingerprint, FNV-1a over each module's function and
 * data counts in list order (sw-save.md 3): a save of another registry is
 * refused. */
unsigned int Saveable_Fingerprint(void);

#endif
