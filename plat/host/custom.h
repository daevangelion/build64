/* SPDX-License-Identifier: MIT */
#ifndef B64_HOST_CUSTOM_H
#define B64_HOST_CUSTOM_H
#include <stdint.h>
#include <sys/types.h>
/* Custom maps on the host (docs/specs/net-custommaps.md): the cache by
 * hash, the cook (tools/cook/n64_custom.py) as a child process, the
 * download the host transport does as a bridge would (plat/host/net.c,
 * B64_NET_UDP: the PC client and the host test clients).
 *
 * Environment: B64_MAP_CACHE (default $XDG_CACHE_HOME/build64/maps, else
 * $HOME/.cache/build64/maps), B64_ROOT (the repository the cook runs in;
 * default the current directory), B64_COOK (the interpreter command, e.g.
 * the pinned venv's `env B64_CONTENT=... .../python`; default python3). */
/* The cache directory, made if missing; NULL when it cannot be. */
const char *host_map_cache(void);
void host_hex(const uint8_t *bytes, uint32_t count, char *out);
/* Start the cook with these arguments (after `-m tools.cook.n64_custom`);
 * its output goes to `log` (appended). The child's pid, or -1. */
pid_t host_cook_start(const char *const *args, const char *log);
/* 1 finished (*status its exit code, -1 killed), 0 running, -1 error. */
int host_cook_poll(pid_t pid, int *status);
int host_cook_run(const char *const *args, const char *log);
/* A whole file into memory of at most `max` bytes: its size, or -1. */
long host_read_file(const char *path, uint8_t **out, uint32_t max);
int host_write_file(const char *path, const uint8_t *bytes, uint32_t count);
/* The slot image file into the host's slot, checked and mounted
 * (engine/res/overlay.h) against the announced hashes (NULL: the file's own,
 * for tools that cooked it themselves). 0, or -1 with `why`. */
int host_overlay_mount_file(const char *path, const uint8_t *map_sha, const uint8_t *art_sha, char why[48]);
/* The content id the clients compare (CRC-32 of the pack's file table). */
uint32_t host_content_id(void);
#endif
