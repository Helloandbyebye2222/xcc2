/* SPDX-License-Identifier: MIT */

/* sema_enum.c - Enumerator constant table and enum tag scopes. */
#include "sema_enum.h"
#include "diag.h"
#include "arena.h"
#include "intconst.h"
#include "pool.h"
#include "symtab.h"

#include <string.h>

typedef struct {
    char *tag;
    Type *ty;
    SourceLoc loc;
} EnumTagEntry;

typedef struct {
    char *name;
    long value;
    SourceLoc loc;
} EnumConstEntry;

/* Enum tags and enumerators are file-wide here (no per-scope pops), so each
 * is a pool of records plus a name index and nothing is ever unbound. */
static Pool tags;
static Pool consts;
static SymTab tag_index;
static SymTab const_index;
static int tables_ready;

static void enum_tables_init(void)
{
    pool_init(&tags, sizeof(EnumTagEntry));
    pool_init(&consts, sizeof(EnumConstEntry));
    symtab_init(&tag_index);
    symtab_init(&const_index);
    tables_ready = 1;
}

void enum_reset(void)
{
    enum_tables_init();
}

static Type *enum_tag_lookup(const char *tag)
{
    EnumTagEntry *e;

    if (!tables_ready)
        return NULL;
    e = symtab_lookup(&tag_index, tag);
    return e ? e->ty : NULL;
}

int enum_const_lookup(const char *name, long *out_value)
{
    EnumConstEntry *e;

    if (!tables_ready)
        return 0;
    e = symtab_lookup(&const_index, name);
    if (!e)
        return 0;
    if (out_value)
        *out_value = e->value;
    return 1;
}

static int enum_ice_lookup(const char *name, long *out, Type **out_ty,
                           void *ctx)
{
    (void)ctx;
    if (!enum_const_lookup(name, out))
        return 0;
    if (out_ty)
        *out_ty = type_int();
    return 1;
}

/* Enumerator values are parsed before full sema, but arithmetic still uses
 * the same typed ICE engine as array bounds and optimizer folding. */
static int enum_ice_eval(Node *n, long *out)
{
    return int_const_eval(n, enum_ice_lookup, int_const_sizeof_type, NULL,
                          out, NULL);
}

static void enum_const_register(char *name, long value, SourceLoc loc)
{
    EnumConstEntry *e;

    if (enum_const_lookup(name, NULL)) {
        diag_error_at(loc, "redefinition of enumerator '%s'", name);
        return;
    }
    if (!tables_ready)
        enum_tables_init();
    e = pool_push(&consts);
    e->name = name;
    e->value = value;
    e->loc = loc;
    symtab_bind(&const_index, name, e);
}

Type *enum_tag_forward(char *tag, SourceLoc loc)
{
    Type *ty = enum_tag_lookup(tag);
    EnumTagEntry *te;

    if (ty)
        return ty;

    ty = type_enum(tag);
    if (!tables_ready)
        enum_tables_init();
    te = pool_push(&tags);
    te->tag = tag;
    te->ty = ty;
    te->loc = loc;
    symtab_bind(&tag_index, tag, te);
    return ty;
}

Type *enum_tag_define(char *tag, Enumerator *list, SourceLoc loc)
{
    Type *ty;
    Enumerator *e;
    long next = 0;

    if (tag) {
        ty = enum_tag_lookup(tag);
        if (ty && ty->is_complete) {
            diag_error_at(loc, "redefinition of enum '%s'", tag);
            return ty;
        }
        if (!ty)
            ty = enum_tag_forward(tag, loc);
    } else {
        ty = type_enum(NULL);
    }

    for (e = list; e; e = e->next) {
        long value = next;

        if (e->value) {
            if (!enum_ice_eval(e->value, &value)) {
                diag_error_at(e->loc,
                              "enumerator value is not an integer constant "
                              "expression");
                value = next;
            }
        }
        enum_const_register(e->name, value, e->loc);
        next = value + 1;
    }

    ty->is_complete = 1;
    return ty;
}
