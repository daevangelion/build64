/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/ai.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
/* Every AI state, numbered in this order (aiStateNumber, ai.c). A state's
 * address differs between targets and builds, its number does not: the
 * save stream and the state hash use the number. A new AISTATE object
 * must be added here. */
#ifndef BLOOD_AISTATES_H
#define BLOOD_AISTATES_H
#define AI_STATES(X) \
 /* ai.c */ X(genIdle) X(genRecoil) \
 /* aibat.c */ X(batIdle) X(batFlyIdle) X(batChase) X(batPonder) X(batGoto) X(batBite) X(batRecoil) \
 X(batSearch) X(batSwoop) X(batFly) X(batTurn) X(batHide) X(batDodgeUp) X(batDodgeUpRight) \
 X(batDodgeUpLeft) X(batDodgeDown) X(batDodgeDownRight) X(batDodgeDownLeft) \
 /* aibeast.c */ X(beastIdle) X(beastChase) X(beastDodge) X(beastGoto) X(beastSlash) X(beastStomp) \
 X(beastSearch) X(beastRecoil) X(beastTeslaRecoil) X(beastSwimIdle) X(beastSwimChase) \
 X(beastSwimDodge) X(beastSwimGoto) X(beastSwimSearch) X(beastSwimSlash) X(beastSwimRecoil) \
 X(beastMorphToBeast) X(beastMorphFromCultist) X(beast138FB4) X(beast138FD0) X(beast138FEC) \
 /* aiboneel.c */ X(eelIdle) X(eelFlyIdle) X(eelChase) X(eelPonder) X(eelGoto) X(eelBite) \
 X(eelRecoil) X(eelSearch) X(eelSwoop) X(eelFly) X(eelTurn) X(eelHide) X(eelDodgeUp) \
 X(eelDodgeUpRight) X(eelDodgeUpLeft) X(eelDodgeDown) X(eelDodgeDownRight) X(eelDodgeDownLeft) \
 /* aiburn.c */ X(cultistBurnIdle) X(cultistBurnChase) X(cultistBurnGoto) X(cultistBurnSearch) \
 X(cultistBurnAttack) X(zombieABurnChase) X(zombieABurnGoto) X(zombieABurnSearch) \
 X(zombieABurnAttack) X(zombieFBurnChase) X(zombieFBurnGoto) X(zombieFBurnSearch) \
 X(zombieFBurnAttack) X(innocentBurnChase) X(innocentBurnGoto) X(innocentBurnSearch) \
 X(innocentBurnAttack) X(beastBurnChase) X(beastBurnGoto) X(beastBurnSearch) X(beastBurnAttack) \
 X(tinycalebBurnChase) X(tinycalebBurnGoto) X(tinycalebBurnSearch) X(tinycalebBurnAttack) \
 /* aicaleb.c */ X(tinycalebIdle) X(tinycalebChase) X(tinycalebDodge) X(tinycalebGoto) \
 X(tinycalebAttack) X(tinycalebSearch) X(tinycalebRecoil) X(tinycalebTeslaRecoil) \
 X(tinycalebSwimIdle) X(tinycalebSwimChase) X(tinycalebSwimDodge) X(tinycalebSwimGoto) \
 X(tinycalebSwimSearch) X(tinycalebSwimAttack) X(tinycalebSwimRecoil) X(tinycaleb139660) \
 X(tinycaleb13967C) X(tinycaleb139698) \
 /* aicerber.c */ X(cerberusIdle) X(cerberusSearch) X(cerberusChase) X(cerberusRecoil) \
 X(cerberusTeslaRecoil) X(cerberusGoto) X(cerberusBite) X(cerberusBurn) X(cerberus3Burn) \
 X(cerberus2Idle) X(cerberus2Search) X(cerberus2Chase) X(cerberus2Recoil) X(cerberus2Goto) \
 X(cerberus2Bite) X(cerberus2Burn) X(cerberus4Burn) X(cerberus139890) X(cerberus1398AC) \
 /* aicult.c */ X(cultistIdle) X(cultistProneIdle) X(fanaticProneIdle) X(cultistProneIdle3) \
 X(cultistChase) X(fanaticChase) X(cultistDodge) X(cultistGoto) X(cultistProneChase) \
 X(cultistProneDodge) X(cultistTThrow) X(cultistSThrow) X(cultistTsThrow) X(cultistDThrow) \
 X(cultist139A78) X(cultist139A94) X(cultist139AB0) X(cultist139ACC) X(cultist139AE8) \
 X(cultistSearch) X(cultistSFire) X(cultistTFire) X(cultistTsFire) X(cultistSProneFire) \
 X(cultistTProneFire) X(cultistTsProneFire) X(cultistTsProneFireFixed) X(cultistRecoil) \
 X(cultistProneRecoil) X(cultistTeslaRecoil) X(cultistSwimIdle) X(cultistSwimChase) \
 X(cultistSwimDodge) X(cultistSwimGoto) X(cultistSwimSearch) X(cultistSSwimFire) X(cultistTSwimFire) \
 X(cultistTsSwimFire) X(cultistSwimRecoil) \
 /* aigarg.c */ X(gargoyleFIdle) X(gargoyleStatueIdle) X(gargoyleFChase) X(gargoyleFGoto) \
 X(gargoyleFSlash) X(gargoyleFThrow) X(gargoyleSThrow) X(gargoyleSBlast) X(gargoyleFRecoil) \
 X(gargoyleFSearch) X(gargoyleFMorph2) X(gargoyleFMorph) X(gargoyleSMorph2) X(gargoyleSMorph) \
 X(gargoyleSwoop) X(gargoyleFly) X(gargoyleTurn) X(gargoyleDodgeUp) X(gargoyleFDodgeUpRight) \
 X(gargoyleFDodgeUpLeft) X(gargoyleDodgeDown) X(gargoyleFDodgeDownRight) X(gargoyleFDodgeDownLeft) \
 X(statueFBreakSEQ) X(statueSBreakSEQ) \
 /* aighost.c */ X(ghostIdle) X(ghostChase) X(ghostGoto) X(ghostSlash) X(ghostThrow) X(ghostBlast) \
 X(ghostRecoil) X(ghostTeslaRecoil) X(ghostSearch) X(ghostSwoop) X(ghostFly) X(ghostTurn) \
 X(ghostDodgeUp) X(ghostDodgeUpRight) X(ghostDodgeUpLeft) X(ghostDodgeDown) X(ghostDodgeDownRight) \
 X(ghostDodgeDownLeft) \
 /* aigilbst.c */ X(gillBeastIdle) X(gillBeastChase) X(gillBeastDodge) X(gillBeastGoto) \
 X(gillBeastBite) X(gillBeastSearch) X(gillBeastRecoil) X(gillBeastSwimIdle) X(gillBeastSwimChase) \
 X(gillBeastSwimDodge) X(gillBeastSwimGoto) X(gillBeastSwimSearch) X(gillBeastSwimBite) \
 X(gillBeastSwimRecoil) X(gillBeast13A138) X(gillBeast13A154) X(gillBeast13A170) \
 /* aihand.c */ X(handIdle) X(hand13A3B4) X(handSearch) X(handChase) X(handRecoil) X(handGoto) \
 X(handJump) \
 /* aihound.c */ X(houndIdle) X(houndSearch) X(houndChase) X(houndRecoil) X(houndTeslaRecoil) \
 X(houndGoto) X(houndBite) X(houndBurn) \
 /* aiinnoc.c */ X(innocentIdle) X(innocentSearch) X(innocentChase) X(innocentRecoil) \
 X(innocentTeslaRecoil) X(innocentGoto) \
 /* aipod.c */ X(podIdle) X(pod13A600) X(podSearch) X(pod13A638) X(podRecoil) X(podChase) \
 X(tentacleIdle) X(tentacle13A6A8) X(tentacle13A6C4) X(tentacle13A6E0) X(tentacle13A6FC) \
 X(tentacle13A718) X(tentacleSearch) X(tentacle13A750) X(tentacleRecoil) X(tentacleChase) \
 /* airat.c */ X(ratIdle) X(ratSearch) X(ratChase) X(ratDodge) X(ratRecoil) X(ratGoto) X(ratBite) \
 /* aispid.c */ X(spidIdle) X(spidChase) X(spidDodge) X(spidGoto) X(spidSearch) X(spidBite) \
 X(spidJump) X(spidBirth) \
 /* aitchern.c */ X(tchernobogIdle) X(tchernobogSearch) X(tchernobogChase) X(tchernobogRecoil) \
 X(tcherno13A9B8) X(tcherno13A9D4) X(tcherno13A9F0) X(tcherno13AA0C) X(tcherno13AA28) \
 /* aizomba.c */ X(zombieAIdle) X(zombieAChase) X(zombieAPonder) X(zombieAGoto) X(zombieAHack) \
 X(zombieASearch) X(zombieARecoil) X(zombieATeslaRecoil) X(zombieARecoil2) X(zombieAStand) \
 X(zombieEIdle) X(zombieEUp2) X(zombieEUp) X(zombie2Idle) X(zombie2Search) X(zombieSIdle) \
 X(zombie13AC2C) \
 /* aizombf.c */ X(zombieFIdle) X(zombieFChase) X(zombieFGoto) X(zombieFDodge) X(zombieFHack) \
 X(zombieFPuke) X(zombieFThrow) X(zombieFSearch) X(zombieFRecoil) X(zombieFTeslaRecoil) \

#endif
