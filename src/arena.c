/* SPDX-License-Identifier: MIT */

/* arena.c - Bump allocator behind every compiler data structure.
 *
 * Memory is carved from large blocks and released all at once; there is no
 * per-object free. Allocation failure and size overflow are fatal. */
#include "arena.h"
#include "ctx.h"
#include "diag.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ArenaBlock Block;
struct ArenaBlock {
    Block *next;
    size_t used;
    size_t cap;
};

static XccArena *cur_arena(void)
{
    return &xcc_ctx_current()->arena;
}

#define BLOCK_MIN ((size_t)1 << 16)
#define ARENA_DEFAULT_ALIGN 16u

static void arena_die_oom(void)
{
    diag_fatal("out of memory");
}

static void arena_die_overflow(void)
{
    diag_fatal("arena allocation size overflow");
}

static size_t align_up_size(size_t n, size_t align)
{
    size_t mask = align - 1;
    if (align == 0 || (align & mask) != 0)
        arena_die_overflow();
    if (n > SIZE_MAX - mask)
        arena_die_overflow();
    return (n + mask) & ~mask;
}

static unsigned char *block_data(Block *b)
{
    uintptr_t p = (uintptr_t)(b + 1);
    p = (p + ARENA_DEFAULT_ALIGN - 1) & ~((uintptr_t)ARENA_DEFAULT_ALIGN - 1);
    return (unsigned char *)p;
}

static Block *new_block(size_t need)
{
    size_t cap = need > BLOCK_MIN ? need : BLOCK_MIN;
    size_t extra = ARENA_DEFAULT_ALIGN - 1;
    if (cap > SIZE_MAX - sizeof(Block) - extra)
        arena_die_overflow();

    XccArena *a = cur_arena();
    size_t bytes = sizeof(Block) + extra + cap;

    if (a->limit != 0 && (bytes > a->limit || a->total > a->limit - bytes))
        arena_die_oom();
    Block *b = malloc(bytes);
    if (!b)
        arena_die_oom();
    b->next = a->head;
    b->used = 0;
    b->cap = cap;
    a->head = b;
    a->total += bytes;
    return b;
}

static void *arena_alloc_align(size_t n, size_t align)
{
    if (align > ARENA_DEFAULT_ALIGN)
        arena_die_overflow();

    XccArena *a = cur_arena();
    size_t used = a->head ? align_up_size(a->head->used, align) : 0;
    if (!a->head || used > a->head->cap || n > a->head->cap - used) {
        new_block(n);
        used = 0;
    }

    if (n > SIZE_MAX - used)
        arena_die_overflow();

    void *p = block_data(a->head) + used;
    a->head->used = used + n;
    return p;
}

void *arena_alloc(size_t n)
{
    return arena_alloc_align(n, ARENA_DEFAULT_ALIGN);
}

void *arena_alloc_zeroed(size_t n)
{
    void *p = arena_alloc(n);
    memset(p, 0, n);
    return p;
}

char *arena_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = arena_alloc_align(n, 1);
    memcpy(p, s, n);
    return p;
}

void arena_release(XccArena *a)
{
    Block *b = a->head;

    while (b) {
        Block *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
    a->total = 0;
}

void arena_free_all(void)
{
    XccCtx *ctx = xcc_ctx_current();

    arena_release(&ctx->arena);
    /* The sema tables lived in that memory. */
    memset(&ctx->sema, 0, sizeof(ctx->sema));
}
