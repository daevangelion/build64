/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/actor.h at befcdd0; see game/sw/LICENSE. */
int DoBeginJump(short SpriteNum);
int DoJump(short SpriteNum);
int DoBeginFall(short SpriteNum);
int DoFall(short SpriteNum);
void KeepActorOnFloor(short SpriteNum);
int DoActorSlide(short SpriteNum);
int DoActorSectorDamage(short SpriteNum);
int DoScaleSprite(short SpriteNum);
