/* SPDX-License-Identifier: MIT */

/* symtab.c - Scoped hash index over names.
 *
 * Each distinct name owns one slot for the life of the table; the slot's
 * `head` points at the chain of bindings, newest first. Popping a scope only
 * moves `head` back along the chain, so slots are never deleted and the open
 * addressing needs no tombstones. */
#include "symtab.h"
#include "arena.h"
#include "diag.h"

#include <string.h>

#define SYMTAB_MIN_CAP 64

void symtab_init(SymTab *t)
{
    memset(t, 0, sizeof(*t));
    pool_init(&t->slots, sizeof(SymSlot));
    pool_init(&t->binds, sizeof(SymBinding));
}

static uint64_t symtab_hash(const char *s)
{
    uint64_t h = 1469598103934665603ULL;

    for (; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    return h;
}

static SymSlot **symtab_probe(SymSlot **table, size_t cap, uint64_t hash,
                              const char *name)
{
    size_t i = (size_t)hash & (cap - 1);

    while (table[i]) {
        if (table[i]->hash == hash && strcmp(table[i]->name, name) == 0)
            break;
        i = (i + 1) & (cap - 1);
    }
    return &table[i];
}

static void symtab_resize(SymTab *t, size_t cap)
{
    SymSlot **table = arena_alloc_zeroed(cap * sizeof(SymSlot *));

    for (size_t i = 0; i < t->cap; i++) {
        if (t->table[i]) {
            SymSlot **dst = symtab_probe(table, cap, t->table[i]->hash,
                                         t->table[i]->name);
            *dst = t->table[i];
        }
    }
    t->table = table;
    t->cap = cap;
}

void symtab_bind(SymTab *t, const char *name, void *value)
{
    uint64_t hash = symtab_hash(name);
    SymSlot **where;
    SymBinding *b;

    if (!t->cap)
        symtab_resize(t, SYMTAB_MIN_CAP);
    where = symtab_probe(t->table, t->cap, hash, name);
    if (!*where) {
        /* Keep load factor at or below one half. */
        if ((t->nslots + 1) * 2 > t->cap) {
            if (t->cap > ((size_t)1 << (sizeof(size_t) * 8 - 2)))
                diag_fatal("symbol table size overflow");
            symtab_resize(t, t->cap * 2);
            where = symtab_probe(t->table, t->cap, hash, name);
        }
        *where = pool_push(&t->slots);
        (*where)->name = name;
        (*where)->hash = hash;
        t->nslots++;
    }
    b = pool_push(&t->binds);
    b->value = value;
    b->slot = *where;
    b->prev = (*where)->head;
    (*where)->head = b;
}

void *symtab_lookup(const SymTab *t, const char *name)
{
    SymSlot **where;

    if (!t->cap)
        return NULL;
    where = symtab_probe(t->table, t->cap, symtab_hash(name), name);
    if (!*where || !(*where)->head)
        return NULL;
    return (*where)->head->value;
}

size_t symtab_mark(const SymTab *t)
{
    return pool_count(&t->binds);
}

void symtab_pop_to(SymTab *t, size_t mark)
{
    size_t n = pool_count(&t->binds);

    while (n > mark) {
        SymBinding *b = pool_at(&t->binds, --n);

        b->slot->head = b->prev;
    }
    pool_truncate(&t->binds, mark);
}
