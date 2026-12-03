/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/inifile.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 sirlemonhead, Nuke.YKT
 * Copyright (C) NoOne */
#include "common_game.h"
#include "inifile.h"

/* One line of the text as the reference's Load makes it a node: its type
 * and its words (first character and length, not NUL-terminated). */
typedef struct ININODE
{
    int type;
    const char *hiWord;
    int nHi;
    const char *loWord;
    int nLo;
} ININODE;

/* isspace of the C locale. */
static bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

/* strTrim(str, 0x03) on the word *pStr of *pLength characters. */
static void strTrim(const char **pStr, int *pLength)
{
    const char *s = *pStr;
    int l = *pLength;
    while (l > 0 && IsSpace(*s))
        s++, l--;
    while (l > 0 && IsSpace(s[l-1]))
        l--;
    *pStr = s;
    *pLength = l;
}

/* Bstrcasecmp(a, b) == 0 for a of nA characters and b of nB (nB < 0: up to
 * its NUL). */
static bool NameEqual(const char *a, int nA, const char *b, int nB)
{
    if (nB < 0)
        for (nB = 0; b[nB]; nB++) { }
    if (nA != nB)
        return false;
    for (int i = 0; i < nA; i++)
    {
        char ca = a[i] >= 'a' && a[i] <= 'z' ? a[i]-32 : a[i];
        char cb = b[i] >= 'a' && b[i] <= 'z' ? b[i]-32 : b[i];
        if (ca != cb)
            return false;
    }
    return true;
}

/* The node of the line at *pPos (IniFile::Load's switch); *pPos moves past
 * the line's end. False at the end of the text. A line ends at CR, LF or
 * NUL: the reference turns each into a NUL (a CR LF pair into one), and the
 * empty lines between are skipped like every empty line. */
static bool NodeNext(const IniFile *pIni, int *pPos, ININODE *pNode)
{
    int n = *pPos;
    if (n >= pIni->nLength)
        return false;
    const char *ss = pIni->pText+n;
    int l = 0;
    while (n+l < pIni->nLength && ss[l] != '\r' && ss[l] != '\n' && ss[l] != '\0')
        l++;
    *pPos = n+l+1;
    memset(pNode, 0, sizeof(*pNode));
    strTrim(&ss, &l);
    if (l == 0)
    {
        pNode->type = kIniNodeEmpty;
        return true;
    }
    switch (*ss)
    {
        case ';':
        case '#':
            pNode->type = kIniNodeComment;
            pNode->hiWord = ss;
            pNode->nHi = l;
            return true;
        case '[':
        {
            int se = 1;
            while (se < l && ss[se] != ']')
                se++;
            if (se < l)
            {
                // section
                pNode->hiWord = ss+1;
                pNode->nHi = se-1;
                strTrim(&pNode->hiWord, &pNode->nHi);
                pNode->type = kIniNodeSection;
                return true;
            }
            // allow it to be a key?
            fallthrough__;
        }
        default:
        {
            int se = 0;
            while (se < l && ss[se] != '=')
                se++;
            if (se == l || se == 0)
            {
                // simple string key
                pNode->type = kIniNodeKeyStr;
                pNode->hiWord = ss;
                pNode->nHi = l;
            }
            else
            {
                // key / value separated
                pNode->type = kIniNodeKeySep;
                pNode->hiWord = ss;
                pNode->nHi = se;
                strTrim(&pNode->hiWord, &pNode->nHi);
                pNode->loWord = ss+se+1;
                pNode->nLo = l-se-1;
                strTrim(&pNode->loWord, &pNode->nLo);
            }
            return true;
        }
    }
}

void IniFile_Init(IniFile *pIni, const char *pText, int nLength)
{
    pIni->pText = pText;
    pIni->nLength = pText ? nLength : 0;
    pIni->numgroups = 0;
    int nPos = 0;
    for (;;)
    {
        int nLine = nPos;
        ININODE node;
        if (!NodeNext(pIni, &nPos, &node))
            break;
        if (node.type != kIniNodeSection)
            continue;
        if (pIni->numgroups == kIniMaxSections)
            ThrowError("INI: more than %d sections", kIniMaxSections);
        pIni->section[pIni->numgroups++] = nLine;
    }
}

int IniFile_SectionFind(const IniFile *pIni, const char *name, int nName)
{
    int i = pIni->numgroups;
    while (--i >= 0)
    {
        int nPos = pIni->section[i];
        ININODE node;
        NodeNext(pIni, &nPos, &node);
        dassert(name != NULL);
        if (NameEqual(node.hiWord, node.nHi, name, nName))
            break;
    }
    return i;
}

int IniFile_KeyFind(const IniFile *pIni, const char *section, int nSection, const char *key)
{
    int nID;
    if ((nID = IniFile_SectionFind(pIni, section, nSection)) >= 0)
    {
        int nPos = pIni->section[nID];
        int nEnd = nID+1 < pIni->numgroups ? pIni->section[nID+1] : pIni->nLength;
        ININODE node;
        NodeNext(pIni, &nPos, &node); /* the section's own line */
        while (nPos < nEnd)
        {
            int nLine = nPos;
            NodeNext(pIni, &nPos, &node);
            switch (node.type)
            {
                case kIniNodeKeySep:
                case kIniNodeKeyStr:
                    if (NameEqual(node.hiWord, node.nHi, key, -1)) return nLine;
                    break;
            }
        }
    }

    return -1;
}

int IniFile_GetKeyString(const IniFile *pIni, const char *section, int nSection, const char *key, const char *pzDefault,
    const char **ppValue)
{
    int nID;
    if ((nID = IniFile_KeyFind(pIni, section, nSection, key)) >= 0)
    {
        ININODE node;
        NodeNext(pIni, &nID, &node);
        if (node.type == kIniNodeKeySep)
        {
            *ppValue = node.loWord;
            return node.nLo;
        }
        *ppValue = node.hiWord;
        return node.nHi;
    }

    *ppValue = pzDefault;
    if (!pzDefault)
        return -1;
    int n = 0;
    while (pzDefault[n])
        n++;
    return n;
}

void IniFile_CopyKeyString(const IniFile *pIni, const char *section, int nSection, const char *key, const char *pzDefault,
    char *pOut, int nCount)
{
    const char *pValue;
    dassert(pzDefault != NULL);
    int n = IniFile_GetKeyString(pIni, section, nSection, key, pzDefault, &pValue);
    int i = 0;
    for (; i < n && i < nCount; i++)
        pOut[i] = pValue[i];
    for (; i < nCount; i++)
        pOut[i] = 0;
}

static int Digit(char c)
{
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'z') return c-'a'+10;
    if (c >= 'A' && c <= 'Z') return c-'A'+10;
    return 99;
}

/* strtol(pVal, NULL, 0) on a value of n characters, stored in an int as the
 * reference does: spaces, a sign, then "0x"/"0X" and hexadecimal digits,
 * "0" and octal digits, or decimal digits, up to the first other
 * character; no digits give 0. The digits accumulate modulo 2^32, which is
 * the reference's 64-bit long converted to int for every value of
 * magnitude below 2^63. */
static int IniStrtol(const char *p, int n)
{
    int i = 0;
    bool bNegative = false;
    uint32_t nBase = 10, nValue = 0;
    while (i < n && IsSpace(p[i]))
        i++;
    if (i < n && (p[i] == '+' || p[i] == '-'))
        bNegative = p[i++] == '-';
    if (i+2 < n && p[i] == '0' && (p[i+1] == 'x' || p[i+1] == 'X') && Digit(p[i+2]) < 16)
    {
        nBase = 16;
        i += 2;
    }
    else if (i < n && p[i] == '0')
        nBase = 8;
    for (; i < n && (uint32_t)Digit(p[i]) < nBase; i++)
        nValue = nValue*nBase+(uint32_t)Digit(p[i]);
    return (int)(bNegative ? 0u-nValue : nValue);
}

int IniFile_GetKeyInt(const IniFile *pIni, const char *section, int nSection, const char *key, int nRetn)
{
    const char *pVal;
    int n;
    if ((n = IniFile_GetKeyString(pIni, section, nSection, key, NULL, &pVal)) >= 0)
        nRetn = IniStrtol(pVal, n);

    return nRetn;
}
