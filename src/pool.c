/* SPDX-License-Identifier: MIT */

/* pool.c - Chunked, address-stable record pool.
 *
 * Replaces the fixed `static Entry table[MAX]` arrays in sema. Chunks come
 * from the arena and are never freed or moved, which keeps pointers handed
 * out earlier valid while the table grows. */
#include "pool.h"
#include "arena.h"
#include "diag.h"

#include <stdint.h>
#include <string.h>

void pool_init(Pool *p, size_t elem_size)
{
    memset(p, 0, sizeof(*p));
    p->elem_size = elem_size;
}

static void pool_grow_directory(Pool *p)
{
    size_t cap = p->dir_cap ? p->dir_cap * 2 : 8;
    void **dir;

    if (cap > SIZE_MAX / sizeof(void *))
        diag_fatal("pool directory size overflow");
    dir = arena_alloc(cap * sizeof(void *));
    if (p->nchunks)
        memcpy(dir, p->chunks, p->nchunks * sizeof(void *));
    p->chunks = dir;
    p->dir_cap = cap;
}

void *pool_push(Pool *p)
{
    size_t chunk = p->count >> POOL_CHUNK_SHIFT;
    size_t slot = p->count & (POOL_CHUNK_RECS - 1);
    char *rec;

    if (chunk == p->nchunks) {
        if (p->nchunks == p->dir_cap)
            pool_grow_directory(p);
        if (p->elem_size > SIZE_MAX / POOL_CHUNK_RECS)
            diag_fatal("pool record size overflow");
        p->chunks[p->nchunks++] =
            arena_alloc(p->elem_size * POOL_CHUNK_RECS);
    }
    rec = (char *)p->chunks[chunk] + slot * p->elem_size;
    memset(rec, 0, p->elem_size);
    p->count++;
    return rec;
}

void *pool_at(const Pool *p, size_t i)
{
    return (char *)p->chunks[i >> POOL_CHUNK_SHIFT] +
           (i & (POOL_CHUNK_RECS - 1)) * p->elem_size;
}

size_t pool_count(const Pool *p)
{
    return p->count;
}

void pool_truncate(Pool *p, size_t n)
{
    if (n < p->count)
        p->count = n;
}
