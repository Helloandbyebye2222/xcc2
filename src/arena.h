/* SPDX-License-Identifier: MIT */
#ifndef XCC_ARENA_H
#define XCC_ARENA_H

#include <stddef.h>

/* A compiler is a batch process: allocate freely, emit, exit.
 * So we bump-allocate and free everything at once. No per-node free.
 *
 * Every function here works on the arena of the current context
 * (xcc_ctx_current()), see ctx.h. */
void *arena_alloc(size_t n);
void *arena_alloc_zeroed(size_t n);
char *arena_strdup(const char *s);

/* Free every block of the current context's arena. */
void arena_free_all(void);
#endif /* XCC_ARENA_H */
