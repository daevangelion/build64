# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
# Capture32GPRs then SR/CAUSE/PC per fatal.c, no unused HI/LO/FPR storage.
.section .text.sys_fatal_capture,"ax",@progbits
.align 2
.set noreorder
.set noat
.globl sys_fatal_capture
.ent sys_fatal_capture
sys_fatal_capture:
 sd $0,0($a0)
 sd $1,8($a0)
 sd $2,16($a0)
 sd $3,24($a0)
 sd $4,32($a0)
 sd $5,40($a0)
 sd $6,48($a0)
 sd $7,56($a0)
 sd $8,64($a0)
 sd $9,72($a0)
 sd $10,80($a0)
 sd $11,88($a0)
 sd $12,96($a0)
 sd $13,104($a0)
 sd $14,112($a0)
 sd $15,120($a0)
 sd $16,128($a0)
 sd $17,136($a0)
 sd $18,144($a0)
 sd $19,152($a0)
 sd $20,160($a0)
 sd $21,168($a0)
 sd $22,176($a0)
 sd $23,184($a0)
 sd $24,192($a0)
 sd $25,200($a0)
 sd $26,208($a0)
 sd $27,216($a0)
 sd $28,224($a0)
 sd $29,232($a0)
 sd $30,240($a0)
 sd $31,248($a0)
 mfc0 $k0,$12
 nop
 sw $k0,256($a0)
 mfc0 $k0,$13
 nop
 sw $k0,260($a0)
 sw $ra,264($a0)
 jr $ra
 nop
.end sys_fatal_capture
