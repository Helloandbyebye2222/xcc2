/* SPDX-License-Identifier: MIT */

/* sema_enum.c - Enumerator values and enum tags. */
#include "sema_enum.h"
#include "sema_typedef.h"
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

/* Enum tags are file-wide here (no per-scope pops). Enumeration constants live
 * with the other ordinary identifiers in sema_typedef.c. */
static Pool tags;
static SymTab tag_index;
static int tables_ready;

static void enum_tables_init(void)
{
    pool_init(&tags, sizeof(EnumTagEntry));
    symtab_init(&tag_index);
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

void enum_const_declare(Enumerator *e, const Enumerator *prev)
{
    long next = prev ? prev->val + 1 : 0;

    e->val = next;
    if (e->value &&
        !int_const_eval(e->value, NULL, int_const_sizeof_type, NULL,
                        &e->val, NULL)) {
        diag_error_at(e->loc,
                      "enumerator value is not an integer constant expression");
        e->val = next;
    }
    typedef_bind_enum_const(e->name, e->val, e->loc);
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

Type *enum_tag_define(char *tag, SourceLoc loc)
{
    Type *ty;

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

    ty->is_complete = 1;
    return ty;
}
