/* SPDX-License-Identifier: MIT */

/* sema_typedef.c - Scoped typedef name table.
 *
 * Binds typedef names, hides them when shadowed, and answers the lexer's
 * "is this identifier a type?" query. */
#include "sema_typedef.h"
#include "ctx.h"
#include "diag.h"
#include "pool.h"
#include "symtab.h"

#include <string.h>

typedef struct {
    char *name;
    Type *ty;
    SourceLoc loc;
    int depth;
    int is_const;   /* enumeration constant; `value` holds it */
    long value;
} TypedefEntry;

/* Entries (typedef names, enumeration constants and other ordinary identifiers) live in a
 * pool; `index` maps a name to its newest entry. Scopes record the entry
 * count at their start. Entries are bound one-to-one with symtab bindings, so
 * that count doubles as the symtab mark. */

static TypedefState *ts(void)
{
    return &xcc_ctx_current()->sema.typedefs;
}

static void typedef_tables_init(void)
{
    pool_init(&ts()->entries, sizeof(TypedefEntry));
    pool_init(&ts()->scope_starts, sizeof(size_t));
    symtab_init(&ts()->name_index);
    ts()->ready = 1;
}

void typedef_reset(void)
{
    typedef_tables_init();
    ts()->cur_depth = 0;
}

void typedef_enter_scope(void)
{
    if (!ts()->ready)
        typedef_tables_init();
    *(size_t *)pool_push(&ts()->scope_starts) = pool_count(&ts()->entries);
    ts()->cur_depth++;
}

void typedef_leave_scope(void)
{
    size_t start;

    if (ts()->cur_depth <= 0)
        return;
    ts()->cur_depth--;
    start = *(size_t *)pool_at(&ts()->scope_starts,
                                  pool_count(&ts()->scope_starts) - 1);
    pool_truncate(&ts()->scope_starts, pool_count(&ts()->scope_starts) - 1);
    symtab_pop_to(&ts()->name_index, start);
    pool_truncate(&ts()->entries, start);
}

/* The newest entry of `name` is also the innermost one, because scopes nest. */
static TypedefEntry *typedef_entry(const char *name)
{
    return ts()->ready ? symtab_lookup(&ts()->name_index, name) : NULL;
}

int typedef_declared_here(const char *name)
{
    TypedefEntry *e = typedef_entry(name);

    return e && e->depth == ts()->cur_depth;
}

int typedef_lookup_loc_here(const char *name, SourceLoc *out_loc)
{
    TypedefEntry *e = typedef_entry(name);

    if (!e || e->depth != ts()->cur_depth)
        return 0;
    *out_loc = e->loc;
    return 1;
}

Type *typedef_lookup(const char *name)
{
    TypedefEntry *e = typedef_entry(name);

    return e ? e->ty : NULL;
}

static TypedefEntry *typedef_push(char *name, Type *ty, SourceLoc loc)
{
    TypedefEntry *e;

    if (!ts()->ready)
        typedef_tables_init();
    e = pool_push(&ts()->entries);
    e->name = name;
    e->ty = ty;
    e->loc = loc;
    e->depth = ts()->cur_depth;
    symtab_bind(&ts()->name_index, name, e);
    return e;
}

static void report_redefinition(const TypedefEntry *prev, const char *what,
                                const char *name, SourceLoc loc)
{
    diag_error_at(loc, "redefinition of %s'%s'", what, name);
    diag_note_at(prev->loc, "previous declaration of '%s' is here", name);
}

void typedef_bind(char *name, Type *ty, SourceLoc loc)
{
    if (!name || !ty)
        return;

    if (typedef_declared_here(name) && !typedef_entry(name)->ty) {
        report_redefinition(typedef_entry(name), "", name, loc);
        return;
    }
    if (typedef_declared_here(name)) {
        SourceLoc prev;
        typedef_lookup_loc_here(name, &prev);
        diag_error_at(loc, "redefinition of typedef '%s'", name);
        diag_note_at(prev, "previous typedef of '%s' is here", name);
        return;
    }

    typedef_push(name, ty, loc);
}

void typedef_hide_name(char *name, SourceLoc loc)
{
    TypedefEntry *e;

    if (!name)
        return;
    e = typedef_entry(name);
    if (e && e->depth == ts()->cur_depth) {
        if (e->is_const) {
            report_redefinition(e, "", name, loc);
            return;
        }
        /* In a block sema reports this; nothing else does at file scope. */
        if (e->ty && ts()->cur_depth == 0) {
            diag_error_at(loc, "redeclared '%s' as different kind of symbol",
                          name);
            diag_note_at(e->loc, "previous declaration of '%s' is here", name);
            return;
        }
    }
    typedef_push(name, NULL, loc);
}

void typedef_bind_enum_const(char *name, long value, SourceLoc loc)
{
    TypedefEntry *e = typedef_entry(name);

    if (e && e->depth == ts()->cur_depth) {
        report_redefinition(e, e->is_const ? "enumerator " : "", name, loc);
        return;
    }
    e = typedef_push(name, NULL, loc);
    e->is_const = 1;
    e->value = value;
}

int typedef_enum_const(const char *name, long *out_value)
{
    TypedefEntry *e = typedef_entry(name);

    if (!e || !e->is_const)
        return 0;
    *out_value = e->value;
    return 1;
}

Enumerator *typedef_scope_constants(void)
{
    Enumerator *list = NULL;
    size_t i;

    if (ts()->cur_depth <= 0)
        return NULL;
    i = *(size_t *)pool_at(&ts()->scope_starts,
                              pool_count(&ts()->scope_starts) - 1);
    for (; i < pool_count(&ts()->entries); i++) {
        TypedefEntry *e = pool_at(&ts()->entries, i);

        if (e->is_const) {
            Enumerator *c = enumerator_new(e->name, NULL, e->loc);

            c->val = e->value;
            list = enumerator_append(list, c);
        }
    }
    return list;
}

Type *typedef_resolve_spec(Type *spec, SourceLoc loc)
{
    Type *t;

    if (!spec || !type_is_typedef_ref(spec))
        return spec;

    t = typedef_lookup(spec->ref_name);
    if (!t) {
        diag_error_at(loc, "unknown type name '%s'", spec->ref_name);
        return type_int();
    }
    return t;
}

void typedef_declare(Type *base, Declarator *decl, SourceLoc loc)
{
    char *name;
    Type *spec;
    Type *ty;

    if (!decl)
        return;

    spec = typedef_resolve_spec(base, loc);
    if (!spec)
        return;

    name = declarator_name(decl);
    if (!name) {
        diag_error_at(loc, "typedef requires a name");
        return;
    }

    ty = type_apply_declarator(spec, decl, loc);
    typedef_bind(name, ty, loc);
}

Type *typedef_resolve_type(Type *ty, SourceLoc loc)
{
    Type *base;
    Type *rb;

    if (!ty)
        return ty;

    if (type_qualifiers(ty) != TQ_NONE) {
        unsigned qualifiers = type_qualifiers(ty);
        Type *resolved = typedef_resolve_type(type_unqualified(ty), loc);
        return type_qualify(resolved, qualifiers);
    }

    if (type_is_typedef_ref(ty))
        return typedef_resolve_type(typedef_resolve_spec(ty, loc), loc);

    if (type_is_pointer(ty)) {
        rb = typedef_resolve_type(ty->base, loc);
        return rb == ty->base ? ty : type_ptr(rb);
    }

    if (type_is_array(ty)) {
        base = typedef_resolve_type(ty->base, loc);
        return base == ty->base ? ty : type_array(base, ty->count);
    }

    if (type_is_record(ty) || type_is_enum(ty))
        return ty;

    return ty;
}
