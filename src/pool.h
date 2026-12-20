/* SPDX-License-Identifier: MIT */
#ifndef XCC_POOL_H
#define XCC_POOL_H

#include <stddef.h>

/* Growable table of fixed-size records whose addresses never move.
 *
 * Records are stored in equally sized chunks taken from the arena, so a
 * pointer returned by pool_push() stays valid for the life of the arena and
 * an index stays valid until the pool is truncated below it. Callers can
 * therefore keep `FuncSym *` or `ScopeBinding *` style pointers into a table
 * that grows without bound, which a realloc'ed array would not allow.
 *
 * Only the small directory of chunk pointers is copied when it grows. */

#define POOL_CHUNK_SHIFT 8
#define POOL_CHUNK_RECS (1u << POOL_CHUNK_SHIFT)

typedef struct {
    size_t elem_size;
    size_t count;
    void **chunks;      /* directory of chunk base pointers */
    size_t nchunks;     /* chunks allocated (kept across truncation) */
    size_t dir_cap;
} Pool;

/* Prepare an empty pool of `elem_size`-byte records. Does not allocate. */
void pool_init(Pool *p, size_t elem_size);

/* Append a zeroed record and return its address. */
void *pool_push(Pool *p);

/* Address of record `i`; `i` must be below pool_count(). */
void *pool_at(const Pool *p, size_t i);

size_t pool_count(const Pool *p);

/* Drop every record at index >= n. Chunks stay allocated and are reused
 * (and re-zeroed) by later pushes. `n` above the count is a no-op. */
void pool_truncate(Pool *p, size_t n);

#endif /* XCC_POOL_H */
