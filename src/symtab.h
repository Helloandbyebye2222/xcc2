/* SPDX-License-Identifier: MIT */
#ifndef XCC_SYMTAB_H
#define XCC_SYMTAB_H

#include "pool.h"

#include <stddef.h>
#include <stdint.h>

/* Scoped name index: maps a name to the value of its newest binding.
 *
 * Binding a name that already has a binding shadows it; popping the newer
 * binding makes the older one visible again, in O(1) per binding. Lookup is
 * an open-addressing hash probe (FNV-1a on the name's bytes), so it does not
 * depend on how many names are bound. This replaces the backwards linear
 * scans over the sema tables while keeping their shadowing behavior.
 *
 * Scope exit is expressed with marks: take symtab_mark() on scope entry and
 * call symtab_pop_to() on exit to drop every binding made since.
 *
 * Name strings are stored by pointer and must outlive the table (arena
 * strings do). Values must be non-NULL: a NULL result means "unbound". The
 * table never stores the values it is given, so the caller keeps ownership
 * of its records (typically a Pool). */

typedef struct SymBinding SymBinding;
typedef struct SymSlot SymSlot;

struct SymBinding {
    void *value;
    SymBinding *prev;   /* binding this one shadows, or NULL */
    SymSlot *slot;
};

struct SymSlot {
    const char *name;
    uint64_t hash;
    SymBinding *head;   /* newest binding, NULL when currently unbound */
};

typedef struct {
    SymSlot **table;    /* power-of-two sized open-addressing array */
    size_t cap;
    size_t nslots;      /* distinct names ever bound */
    Pool slots;
    Pool binds;         /* bindings in push order, for symtab_pop_to */
} SymTab;

void symtab_init(SymTab *t);

/* Bind `name` to `value` (non-NULL), shadowing any existing binding. */
void symtab_bind(SymTab *t, const char *name, void *value);

/* Value of the newest binding of `name`, or NULL if unbound. */
void *symtab_lookup(const SymTab *t, const char *name);

/* Number of live bindings; usable as a scope mark. */
size_t symtab_mark(const SymTab *t);

/* Drop bindings until only `mark` remain, restoring shadowed ones. */
void symtab_pop_to(SymTab *t, size_t mark);

#endif /* XCC_SYMTAB_H */
