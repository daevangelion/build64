/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/inifile.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 sirlemonhead, Nuke.YKT
 * Copyright (C) NoOne */
#ifndef BLOOD_INIFILE_H
#define BLOOD_INIFILE_H
#include "common_game.h"

/* The reference's IniFile, read only, as lookups over INI text the engine
 * keeps resident (eng_res ENG_RES_INI): no node list and no copies of the
 * words. A lookup reads the lines it passes with the rules of the
 * reference's Load at its default flags (INI_SKIPCM|INI_SKIPZR): a line
 * ends at CR, LF or NUL; it is trimmed of spaces at both ends; empty lines
 * and lines starting with ';' or '#' are skipped; a line starting with '['
 * that holds a ']' is a section, named by the trimmed text between them;
 * any other line is a key: with an '=' after its first character, the
 * trimmed text before the first '=' is the key and the trimmed text after
 * it the value, else the whole line is both. Section and key names compare
 * without letter case; the last section of a name is the one searched,
 * from its header to the next section. Quotes have no meaning.
 * The section headers are indexed at IniFile_Init (offsets into the text,
 * kIniMaxSections of them; more is fatal). */
#define kIniMaxSections 128

enum
{
    kIniNodeEmpty   = 0,
    kIniNodeComment = 1,
    kIniNodeSection = 2,
    kIniNodeKeyStr  = 3,
    kIniNodeKeySep  = 4,
};

typedef struct IniFile {
    const char *pText;
    int nLength;
    int numgroups;
    int section[kIniMaxSections]; /* offset of each section's header line, in text order */
} IniFile;

/* The reference's IniFile(pRaw, nLength) with Load. pText may be NULL with
 * nLength 0: an empty file. */
void IniFile_Init(IniFile *pIni, const char *pText, int nLength);
/* Section and key names: nName characters, or up to the NUL with nName < 0.
 * SectionFind: the section's index (0..numgroups-1) or -1. KeyFind: the
 * offset of the key's line in the text or -1. */
int IniFile_SectionFind(const IniFile *pIni, const char *name, int nName);
int IniFile_KeyFind(const IniFile *pIni, const char *section, int nSection, const char *key);
/* The key's value as the reference's GetKeyString returns it: *ppValue its
 * first character (the text is not NUL-terminated) and the result its
 * length; pzDefault and its length when the key is absent; -1 (and *ppValue
 * NULL) when the key is absent and pzDefault is NULL. */
int IniFile_GetKeyString(const IniFile *pIni, const char *section, int nSection, const char *key, const char *pzDefault,
    const char **ppValue);
/* strncpy(pOut, GetKeyString(section, key, pzDefault), nCount); pzDefault
 * must not be NULL. */
void IniFile_CopyKeyString(const IniFile *pIni, const char *section, int nSection, const char *key, const char *pzDefault,
    char *pOut, int nCount);
/* strtol(value, NULL, 0) of the key's value, nRetn when absent (default
 * -1). */
int IniFile_GetKeyInt(const IniFile *pIni, const char *section, int nSection, const char *key, int nRetn);

static inline bool IniFile_KeyExists(const IniFile *pIni, const char *section, int nSection, const char *key)
{
    return IniFile_KeyFind(pIni, section, nSection, key) >= 0;
}

static inline bool IniFile_SectionExists(const IniFile *pIni, const char *name, int nName)
{
    return IniFile_SectionFind(pIni, name, nName) >= 0;
}
#endif
