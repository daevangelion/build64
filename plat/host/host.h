/* SPDX-License-Identifier: MIT */
#ifndef B64_HOST_H
#define B64_HOST_H
/* Host-only: bind the modelled cart to a file (the built ROM, or a test
 * fixture). Returns its size, or -1 (unreadable, over 64 MiB, read pending). */
int sys_cart_open(const char *path);
/* Where sys_shot_index writes: the --shot path. */
void sys_shot_base(const char *path);
int b64_selftest(void);
#endif
