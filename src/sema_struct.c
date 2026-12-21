/* SPDX-License-Identifier: MIT */

/* sema_struct.c - Struct and union tag scopes and layout. */
#include "sema_struct.h"
#include "ctx.h"
#include "diag.h"
#include "arena.h"
#include "intconst.h"
#include "pool.h"
#include "symtab.h"

#include <limits.h>
#include <string.h>

/* C89 5.2.4.1 only guarantees this many members in one struct or union.
 * Larger ones compile, with a warning for code that must stay portable. */
#define STRUCT_MEMBERS_PORTABLE 127

typedef struct {
    char *tag;
    Type *ty;
    SourceLoc loc;
    TagKind kind;   /* all tags share one namespace (C89 3.1.2.3) */
    size_t index;   /* position in `tags`; scope starts are such positions */
} StructTagEntry;

/* Tag entries live in a pool (stable addresses, no size cap); `index` finds
 * the newest entry of a name in O(1). `scopes` holds the entry count at each
 * open scope's start. */

/* A tag declared in a parameter list, to be re-bound in the function body. */
struct ScopeTag {
    char *tag;
    Type *ty;
    SourceLoc loc;
    TagKind kind;
    ScopeTag *next;
};

static StructTagState *tg(void)
{
    return &xcc_ctx_current()->sema.tags;
}

static void struct_tables_init(void)
{
    pool_init(&tg()->tags, sizeof(StructTagEntry));
    pool_init(&tg()->scopes, sizeof(size_t));
    symtab_init(&tg()->tag_index);
    tg()->ready = 1;
}

void struct_tag_reset(void)
{
    struct_tables_init();
}

void struct_tag_enter_scope(void)
{
    if (!tg()->ready)
        struct_tables_init();
    *(size_t *)pool_push(&tg()->scopes) = pool_count(&tg()->tags);
}

void struct_tag_leave_scope(void)
{
    size_t start;

    if (!tg()->ready || pool_count(&tg()->scopes) == 0)
        return;
    start = *(size_t *)pool_at(&tg()->scopes, pool_count(&tg()->scopes) - 1);
    pool_truncate(&tg()->scopes, pool_count(&tg()->scopes) - 1);
    symtab_pop_to(&tg()->tag_index, start);
    pool_truncate(&tg()->tags, start);
}

Type *struct_tag_lookup(const char *tag)
{
    StructTagEntry *e;

    if (!tg()->ready)
        return NULL;
    e = symtab_lookup(&tg()->tag_index, tag);
    return e ? e->ty : NULL;
}

static Type *struct_type_new(char *tag, int is_union)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = is_union ? TY_UNION : TY_STRUCT;
    t->tag = tag;
    t->is_complete = 0;
    t->size = 0;
    t->align = 1;
    return t;
}

void struct_tag_register(char *tag, Type *ty, TagKind kind, SourceLoc loc)
{
    StructTagEntry *e;

    if (!tg()->ready)
        struct_tables_init();
    e = pool_push(&tg()->tags);
    e->tag = tag;
    e->ty = ty;
    e->loc = loc;
    e->kind = kind;
    e->index = pool_count(&tg()->tags) - 1;
    symtab_bind(&tg()->tag_index, tag, e);
}

/* Return the existing entry for `tag`, or NULL. Reports a kind mismatch
 * (`struct S` vs `union S` or `enum S`) since all share the tag namespace. */
static StructTagEntry *struct_tag_entry(const char *tag, TagKind kind,
                                        SourceLoc loc, int current_scope_only,
                                        int *mismatch)
{
    StructTagEntry *e;
    size_t first = 0;

    if (mismatch)
        *mismatch = 0;
    if (!tg()->ready)
        return NULL;
    if (current_scope_only && pool_count(&tg()->scopes) > 0)
        first = *(size_t *)pool_at(&tg()->scopes,
                                   pool_count(&tg()->scopes) - 1);

    /* The newest entry of this name is the only candidate: anything in the
     * current scope is newer than everything outside it. */
    e = symtab_lookup(&tg()->tag_index, tag);
    if (!e || e->index < first)
        return NULL;
    if (e->kind != kind) {
        diag_error_at(loc,
                      "use of '%s' with tag type that does not match "
                      "previous declaration", tag);
        diag_note_at(e->loc, "previous declaration of '%s' is here", tag);
        if (mismatch)
            *mismatch = 1;
    }
    return e;
}

static int ice_eval(Node *n, long *out)
{
    return int_const_eval(n, NULL, int_const_sizeof_type, NULL,
                          out, NULL);
}

static int is_bitfield_spec(Type *ty)
{
    if (!ty || !type_is_integer(ty))
        return 0;
    return ty->width == IW_INT;
}

static int member_type_ok(Type *ty, SourceLoc loc)
{
    if (!ty)
        return 0;
    if (type_is_void(ty)) {
        diag_error_at(loc, "struct member cannot have void type");
        return 0;
    }
    if (ty->kind == TY_FUNC) {
        diag_error_at(loc, "struct member cannot be a function");
        return 0;
    }
    if (type_is_record(ty) && !type_struct_is_complete(ty)) {
        diag_error_at(loc, "struct member has incomplete type '%s'",
                      type_name(ty));
        return 0;
    }
    if (type_is_array(ty) && type_array_elem(ty) &&
        type_is_record(type_array_elem(ty)) &&
        !type_struct_is_complete(type_array_elem(ty))) {
        diag_error_at(loc, "array of incomplete struct type is not allowed");
        return 0;
    }
    return 1;
}

static Member *fields_to_members(StructField *fields, int *out_n, SourceLoc loc)
{
    Member *members;
    int nmembers = 0;
    size_t nfields = 0;
    StructField *f;

    for (f = fields; f; f = f->next)
        nfields++;
    members = nfields ? arena_alloc(nfields * sizeof(*members)) : NULL;

    for (f = fields; f; f = f->next) {
        char *name = f->decl ? declarator_name(f->decl) : NULL;
        Type *mty;
        Member m = {0};
        long width = 0;

        if (!f->decl || !f->decl->bit_width_expr) {
            if (!name) {
                diag_error_at(f->loc, "struct member requires a name");
                continue;
            }
            mty = type_apply_declarator(f->spec, f->decl, f->loc);
            if (!member_type_ok(mty, f->loc))
                continue;
        } else {
            if (!f->spec || !is_bitfield_spec(f->spec)) {
                diag_error_at(f->loc, "bit-field has invalid type");
                continue;
            }
            if (!ice_eval(f->decl->bit_width_expr, &width)) {
                diag_error_at(f->loc,
                              "bit-field width is not an integer constant expression");
                continue;
            }
            if (width < 0) {
                diag_error_at(f->loc, "bit-field width is negative");
                continue;
            }
            if (width == 0 && name) {
                diag_error_at(f->loc, "zero width for bit-field '%s'", name);
                continue;
            }
            if (width > (long)(sizeof(unsigned int) * 8)) {
                diag_error_at(f->loc, "bit-field width exceeds int size");
                continue;
            }
            mty = f->decl ? type_apply_declarator(f->spec, f->decl, f->loc) : f->spec;
        }

        m.name = name;
        m.ty = mty;
        m.is_bitfield = f->decl && f->decl->bit_width_expr != NULL;
        m.bit_width = (int)width;
        m.bit_offset = 0;
        members[nmembers++] = m;
    }

    if (out_n)
        *out_n = nmembers;
    (void)loc;
    return members;
}

static int members_compatible(Member *a, int na, Member *b, int nb)
{
    if (na != nb)
        return 0;
    for (int i = 0; i < na; i++) {
        if ((a[i].name == NULL) != (b[i].name == NULL))
            return 0;
        if (a[i].name && strcmp(a[i].name, b[i].name) != 0)
            return 0;
        if (!type_same(a[i].ty, b[i].ty))
            return 0;
        if (a[i].is_bitfield != b[i].is_bitfield)
            return 0;
        if (a[i].is_bitfield &&
            (a[i].bit_width != b[i].bit_width ||
             a[i].bit_offset != b[i].bit_offset))
            return 0;
    }
    return 1;
}

Type *struct_tag_find(const char *tag, TagKind kind, SourceLoc loc,
                      int current_scope_only, int *mismatch)
{
    StructTagEntry *e = struct_tag_entry(tag, kind, loc, current_scope_only,
                                         mismatch);

    return e ? e->ty : NULL;
}

ScopeTag *struct_tag_scope_tags(void)
{
    ScopeTag *list = NULL;
    size_t first;

    if (!tg()->ready || pool_count(&tg()->scopes) == 0)
        return NULL;
    first = *(size_t *)pool_at(&tg()->scopes,
                                   pool_count(&tg()->scopes) - 1);
    for (size_t i = pool_count(&tg()->tags); i > first; i--) {
        StructTagEntry *e = pool_at(&tg()->tags, i - 1);
        ScopeTag *t = arena_alloc(sizeof(*t));

        *t = (ScopeTag){ e->tag, e->ty, e->loc, e->kind, list };
        list = t;
    }
    return list;
}

void struct_tag_rebind(const ScopeTag *list)
{
    for (; list; list = list->next)
        struct_tag_register(list->tag, list->ty, list->kind, list->loc);
}

static Type *record_tag_forward(char *tag, int is_union, SourceLoc loc)
{
    TagKind kind = is_union ? TAG_UNION : TAG_STRUCT;
    int mismatch = 0;
    StructTagEntry *e = struct_tag_entry(tag, kind, loc, 0, &mismatch);
    Type *ty;

    if (mismatch)
        return struct_type_new(tag, is_union);
    if (e)
        return e->ty;

    ty = struct_type_new(tag, is_union);
    struct_tag_register(tag, ty, kind, loc);
    return ty;
}

/* A bare `struct Tag;` declares the tag in the current scope, hiding any
 * outer one (C89 3.5.2.3). */
static Type *record_tag_declare(char *tag, int is_union, SourceLoc loc)
{
    TagKind kind = is_union ? TAG_UNION : TAG_STRUCT;
    int mismatch = 0;
    StructTagEntry *e = struct_tag_entry(tag, kind, loc, 1, &mismatch);
    Type *ty;

    if (e && !mismatch)
        return e->ty;
    ty = struct_type_new(tag, is_union);
    if (!mismatch)
        struct_tag_register(tag, ty, kind, loc);
    return ty;
}

static Type *record_tag_define(char *tag, StructField *fields, int is_union,
                               SourceLoc loc)
{
    int mismatch = 0;
    StructTagEntry *e = tag
                      ? struct_tag_entry(tag, is_union ? TAG_UNION : TAG_STRUCT,
                                         loc, 1, &mismatch)
                      : NULL;
    Type *ty = (e && !mismatch) ? e->ty : NULL;
    const char *kw = is_union ? "union" : "struct";
    Member *members;
    int nmembers = 0;
    int i;

    members = fields_to_members(fields, &nmembers, loc);
    for (i = 0; i < nmembers; i++) {
        if (!members[i].is_bitfield && !member_type_ok(members[i].ty, loc)) {
            if (ty)
                return ty;
            if (tag)
                return record_tag_forward(tag, is_union, loc);
            return struct_type_new(NULL, is_union);
        }
    }

    if (ty && type_struct_is_complete(ty)) {
        if (!members_compatible(ty->members, ty->nmembers, members, nmembers)) {
            SourceLoc prev = loc;
            for (size_t j = 0; j < pool_count(&tg()->tags); j++) {
                StructTagEntry *te = pool_at(&tg()->tags, j);

                if (te->ty == ty) {
                    prev = te->loc;
                    break;
                }
            }
            diag_error_at(loc, "redefinition of %s '%s'", kw, tag);
            diag_note_at(prev, "previous definition of %s '%s' is here", kw, tag);
        }
        return ty;
    }

    if (!ty) {
        ty = struct_type_new(tag, is_union);
        if (tag && !mismatch)
            struct_tag_register(tag, ty, is_union ? TAG_UNION : TAG_STRUCT,
                                loc);
    }

    ty->members = members;
    ty->nmembers = nmembers;
    ty->is_complete = 1;
    type_struct_layout(ty);
    if (nmembers > STRUCT_MEMBERS_PORTABLE)
        diag_warn(W_LARGE_STRUCT, loc,
                  "%s has %d members; the C standard only guarantees %d",
                  kw, nmembers, STRUCT_MEMBERS_PORTABLE);
    return ty;
}

Type *struct_tag_forward(char *tag, SourceLoc loc)
{
    return record_tag_forward(tag, 0, loc);
}

Type *union_tag_forward(char *tag, SourceLoc loc)
{
    return record_tag_forward(tag, 1, loc);
}

Type *struct_tag_declare(char *tag, SourceLoc loc)
{
    return record_tag_declare(tag, 0, loc);
}

Type *union_tag_declare(char *tag, SourceLoc loc)
{
    return record_tag_declare(tag, 1, loc);
}

Type *struct_tag_define(char *tag, StructField *fields, SourceLoc loc)
{
    return record_tag_define(tag, fields, 0, loc);
}

Type *union_tag_define(char *tag, StructField *fields, SourceLoc loc)
{
    return record_tag_define(tag, fields, 1, loc);
}
