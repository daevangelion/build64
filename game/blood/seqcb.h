/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/seq.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */

/* The sequence callback clients. The reference numbers them while its static
 * objects are constructed (seqRegisterClient); the port fixes the numbers
 * here. A client that is file-local in the reference carries its file's name:
 * id `<file>_<id>`, function `<file>_<function>`, defined without `static`. */
#ifndef BLOOD_SEQCB_H
#define BLOOD_SEQCB_H
#define SEQ_CLIENTS(X) \
 X(nFireballClient, FireballSeqCallback) \
 X(dword_2192D8, sub_38938) \
 X(nNapalmClient, NapalmSeqCallback) \
 X(dword_2192E0, sub_3888C) \
 X(nTreeToGibClient, TreeToGibCallback) \
 X(nDudeToGibClient1, DudeToGibCallback1) \
 X(nDudeToGibClient2, DudeToGibCallback2) \
 X(aibat_nBiteClient, aibat_BiteSeqCallback) \
 X(aibeast_nSlashClient, aibeast_SlashSeqCallback) \
 X(aibeast_nStompClient, aibeast_StompSeqCallback) \
 X(aiboneel_nBiteClient, aiboneel_BiteSeqCallback) \
 X(aiburn_nBurnClient, aiburn_BurnSeqCallback) \
 X(aicaleb_nAttackClient, aicaleb_SeqAttackCallback) \
 X(aicerber_nBiteClient, aicerber_BiteSeqCallback) \
 X(aicerber_nBurnClient, aicerber_BurnSeqCallback) \
 X(aicerber_nBurnClient2, aicerber_BurnSeqCallback2) \
 X(aicult_nTommyClient, aicult_TommySeqCallback) \
 X(aicult_nTeslaClient, aicult_TeslaSeqCallback) \
 X(aicult_nShotClient, aicult_ShotSeqCallback) \
 X(aicult_nThrowClient, aicult_ThrowSeqCallback) \
 X(aicult_n68170Client, aicult_sub_68170) \
 X(aicult_n68230Client, aicult_sub_68230) \
 X(aigarg_nSlashFClient, aigarg_SlashFSeqCallback) \
 X(aigarg_nThrowFClient, aigarg_ThrowFSeqCallback) \
 X(aigarg_nThrowSClient, aigarg_ThrowSSeqCallback) \
 X(aigarg_nBlastSClient, aigarg_BlastSSeqCallback) \
 X(aighost_nSlashClient, aighost_SlashSeqCallback) \
 X(aighost_nThrowClient, aighost_ThrowSeqCallback) \
 X(aighost_nBlastClient, aighost_BlastSeqCallback) \
 X(aigilbst_nGillBiteClient, aigilbst_GillBiteSeqCallback) \
 X(aihand_nJumpClient, aihand_HandJumpSeqCallback) \
 X(aihound_nBiteClient, aihound_BiteSeqCallback) \
 X(aihound_nBurnClient, aihound_BurnSeqCallback) \
 X(aipod_dword_279B34, aipod_sub_6FFA0) \
 X(aipod_dword_279B38, aipod_sub_70284) \
 X(aipod_dword_279B3C, aipod_sub_6FF08) \
 X(aipod_dword_279B40, aipod_sub_6FF54) \
 X(airat_nBiteClient, airat_BiteSeqCallback) \
 X(aispid_nBiteClient, aispid_SpidBiteSeqCallback) \
 X(aispid_nJumpClient, aispid_SpidJumpSeqCallback) \
 X(aispid_nBirthClient, aispid_SpidBirthSeqCallback) \
 X(aitchern_dword_279B54, aitchern_sub_71BD4) \
 X(aitchern_dword_279B58, aitchern_sub_720AC) \
 X(aitchern_dword_279B5C, aitchern_sub_71A90) \
 X(aizomba_nHackClient, aizomba_HackSeqCallback) \
 X(aizomba_nStandClient, aizomba_StandSeqCallback) \
 X(aizombf_nHackClient, aizombf_HackSeqCallback) \
 X(aizombf_nPukeClient, aizombf_PukeSeqCallback) \
 X(aizombf_nThrowClient, aizombf_ThrowSeqCallback) \
 X(nPlayerSurviveClient, PlayerSurvive) \
 X(nPlayerKneelClient, PlayerKneelsOver) \
 X(nFireballTrapClient, FireballTrapSeqCallback) \
 X(nMGunFireClient, MGunFireSeqCallback) \
 X(nMGunOpenClient, MGunOpenSeqCallback)
enum {
#define X(id, fn) id,
 SEQ_CLIENTS(X)
#undef X
 kSeqClientMax
};
#define X(id, fn) void fn(int, int);
SEQ_CLIENTS(X)
#undef X
#endif
