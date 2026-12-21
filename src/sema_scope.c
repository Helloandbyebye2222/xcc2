/* SPDX-License-Identifier: MIT */

/* sema_scope.c - Block scopes and stack-frame layout for locals. */
#include "sema_scope.h"
#include "sema_functab.h"
#include "ctx.h"
#include "diag.h"
#include "arena.h"
#include "type.h"
#include "pool.h"
#include "symtab.h"

#include <stdint.h>
#include <string.h>

/* Bindings and frame locals live in pools, so a function may have any number
 * of them and pointers handed out stay valid. Lookups go through a name index
 * (bindings) or an offset index (frame locals) instead of scanning. */

static SemaScopeState *ss(void)
{
    return &xcc_ctx_current()->sema.scope;
}

static int promotable_scalar_type(Type *ty)
{
    int size = type_size(ty);

    return !type_is_volatile(ty) && type_is_scalar(ty) &&
           (size == 4 || size == 8 ||
            (size == 16 && type_is_floating(ty)));
}

static void scope_tables_init(void)
{
    pool_init(&ss()->locals, sizeof(ScopeBinding));
    pool_init(&ss()->frame_locals, sizeof(FrameLocal));
    pool_init(&ss()->scopes, sizeof(size_t));
    symtab_init(&ss()->local_index);
    ss()->offset_index = NULL;
    ss()->offset_index_cap = 0;
    ss()->offset_index_used = 0;
    ss()->ready = 1;
}

void scope_init_translation_unit(void)
{
    scope_tables_init();
    ss()->cur_offset = 0;
}

void scope_reset(void)
{
    if (!ss()->ready) {
        scope_tables_init();
    } else {
        symtab_pop_to(&ss()->local_index, 0);
        pool_truncate(&ss()->locals, 0);
        pool_truncate(&ss()->frame_locals, 0);
        pool_truncate(&ss()->scopes, 0);
        /* Keep a modest index for reuse; drop one a huge function grew. */
        if (ss()->offset_index_cap > 4096) {
            ss()->offset_index = NULL;
            ss()->offset_index_cap = 0;
        } else if (ss()->offset_index_cap) {
            memset(ss()->offset_index, 0,
                   ss()->offset_index_cap * sizeof(*ss()->offset_index));
        }
        ss()->offset_index_used = 0;
    }
    ss()->cur_offset = 0;
}

void enter_scope(void)
{
    if (!ss()->ready)
        scope_tables_init();
    *(size_t *)pool_push(&ss()->scopes) = pool_count(&ss()->locals);
}

void leave_scope(void)
{
    size_t start;

    if (!ss()->ready || pool_count(&ss()->scopes) == 0)
        return;
    start = *(size_t *)pool_at(&ss()->scopes, pool_count(&ss()->scopes) - 1);
    pool_truncate(&ss()->scopes, pool_count(&ss()->scopes) - 1);
    symtab_pop_to(&ss()->local_index, start);
    pool_truncate(&ss()->locals, start);
}

/* Index of the innermost scope's first binding (0 outside any scope). */
static size_t scope_start(void)
{
    if (!ss()->ready || pool_count(&ss()->scopes) == 0)
        return 0;
    return *(size_t *)pool_at(&ss()->scopes, pool_count(&ss()->scopes) - 1);
}

static ScopeBinding *binding_push(void)
{
    ScopeBinding *b;

    if (!ss()->ready)
        scope_tables_init();
    b = pool_push(&ss()->locals);
    b->index = (int)(pool_count(&ss()->locals) - 1);
    return b;
}

int scope_lookup(const char *name, int *out_offset, Type **out_ty)
{
    ScopeBinding *binding = scope_lookup_binding(name);

    if (!binding)
        return 0;
    if (out_offset)
        *out_offset = binding->offset;
    if (out_ty)
        *out_ty = binding->ty;
    return 1;
}

ScopeBinding *scope_lookup_binding(const char *name)
{
    return ss()->ready ? symtab_lookup(&ss()->local_index, name) : NULL;
}

/* The newest binding of a name is in the innermost scope that declares it, so
 * it is "here" exactly when it was made at or after this scope's start. */
ScopeBinding *scope_lookup_binding_here(const char *name)
{
    ScopeBinding *b = scope_lookup_binding(name);

    return b && (size_t)b->index >= scope_start() ? b : NULL;
}

int scope_declared_here(const char *name)
{
    return scope_lookup_binding_here(name) != NULL;
}

static size_t offset_hash(int offset)
{
    uint32_t x = (uint32_t)offset;

    x ^= x >> 16;
    x *= 0x45d9f3bu;
    x ^= x >> 16;
    return x;
}

/* First frame local with this offset, or NULL. */
static FrameLocal *find_frame_local(int offset)
{
    size_t i;

    if (!ss()->offset_index_cap)
        return NULL;
    i = offset_hash(offset) & (ss()->offset_index_cap - 1);
    while (ss()->offset_index[i]) {
        FrameLocal *fl =
            pool_at(&ss()->frame_locals, ss()->offset_index[i] - 1);

        if (fl->offset == offset)
            return fl;
        i = (i + 1) & (ss()->offset_index_cap - 1);
    }
    return NULL;
}

static void offset_index_insert(size_t pos)
{
    FrameLocal *fl = pool_at(&ss()->frame_locals, pos);
    size_t i = offset_hash(fl->offset) & (ss()->offset_index_cap - 1);

    while (ss()->offset_index[i]) {
        FrameLocal *other =
            pool_at(&ss()->frame_locals, ss()->offset_index[i] - 1);

        if (other->offset == fl->offset)
            return;                     /* first allocation keeps the slot */
        i = (i + 1) & (ss()->offset_index_cap - 1);
    }
    ss()->offset_index[i] = (uint32_t)(pos + 1);
    ss()->offset_index_used++;
}

static void offset_index_grow(void)
{
    size_t cap = ss()->offset_index_cap ? ss()->offset_index_cap * 2 : 64;

    ss()->offset_index = arena_alloc_zeroed(cap * sizeof(*ss()->offset_index));
    ss()->offset_index_cap = cap;
    ss()->offset_index_used = 0;
    for (size_t i = 0; i < pool_count(&ss()->frame_locals); i++)
        offset_index_insert(i);
}

/* Record a stack object so address_taken and promotability can be looked up
 * by offset later. */
static void frame_local_add(int offset, int size, Type *ty)
{
    FrameLocal *fl = pool_push(&ss()->frame_locals);

    *fl = (FrameLocal){
        .offset = offset,
        .size = size,
        .promotable_scalar = promotable_scalar_type(ty),
        .is_volatile = type_is_volatile(ty),
    };
    if ((ss()->offset_index_used + 1) * 2 > ss()->offset_index_cap)
        offset_index_grow();            /* reindexes every record, new one too */
    else
        offset_index_insert(pool_count(&ss()->frame_locals) - 1);
}

/* Reserve stack space for a local object (type-aware size and alignment). */
static int align_down(int off, int align)
{
    unsigned u = (unsigned)(-off);
    unsigned rem = u % (unsigned)align;

    if (rem != 0)
        off -= (int)rem;
    return off;
}

int scope_alloc_local(Type *ty)
{
    int size = type_size(ty);
    int align = type_align(ty);

    if (size < 1) {
        diag_error("invalid object size for local variable");
        size = 1;
    }
    ss()->cur_offset -= size;
    if (align > 1)
        ss()->cur_offset = align_down(ss()->cur_offset, align);
    frame_local_add(ss()->cur_offset, size, ty);
    return ss()->cur_offset;
}

int scope_lookup_loc_here(const char *name, SourceLoc *out_loc)
{
    ScopeBinding *b = scope_lookup_binding_here(name);

    if (!b)
        return 0;
    *out_loc = b->loc;
    return 1;
}

void scope_bind(char *name, Type *ty, int offset, SourceLoc loc,
                int is_register)
{
    ScopeBinding *b = binding_push();

    b->name = name;
    b->ty = ty;
    b->offset = offset;
    b->loc = loc;
    b->kind = SCOPE_AUTO_OBJECT;
    b->is_register = is_register;
    symtab_bind(&ss()->local_index, name, b);

    /* Stack-passed parameters have caller-frame offsets and therefore do not
       pass through scope_alloc_local().  Record them here as frame objects. */
    if (!find_frame_local(offset))
        frame_local_add(offset, type_size(ty), ty);
}

void scope_bind_static(char *name, Type *ty, char *symbol_name, SourceLoc loc)
{
    ScopeBinding *b = binding_push();

    b->name = name;
    b->ty = ty;
    b->loc = loc;
    b->kind = SCOPE_STATIC_OBJECT;
    b->symbol_name = symbol_name;
    symtab_bind(&ss()->local_index, name, b);
}

void scope_bind_linked(char *name, Type *ty, ScopeBindingKind kind,
                       FuncSym *entity, SourceLoc loc)
{
    ScopeBinding *b = binding_push();

    b->name = name;
    b->ty = ty;
    b->loc = loc;
    b->kind = kind;
    b->symbol_name = entity ? entity->name : name;
    b->entity = entity;
    symtab_bind(&ss()->local_index, name, b);
}

void scope_mark_address_taken(const char *name)
{
    ScopeBinding *b = scope_lookup_binding(name);
    FrameLocal *frame_local;

    if (!b || b->kind != SCOPE_AUTO_OBJECT)
        return;
    b->address_taken = 1;
    frame_local = find_frame_local(b->offset);
    if (frame_local)
        frame_local->address_taken = 1;
}

int scope_is_register(const char *name)
{
    ScopeBinding *binding = scope_lookup_binding(name);

    return binding && binding->kind == SCOPE_AUTO_OBJECT &&
           binding->is_register;
}

int scope_offset_address_taken(int offset)
{
    FrameLocal *frame_local = find_frame_local(offset);
    return frame_local ? frame_local->address_taken : 0;
}

void scope_export_frame_locals(FrameLocal **out, int *out_n)
{
    size_t n = ss()->ready ? pool_count(&ss()->frame_locals) : 0;
    FrameLocal *fl = arena_alloc(n * sizeof(*fl));

    for (size_t i = 0; i < n; i++)
        fl[i] = *(FrameLocal *)pool_at(&ss()->frame_locals, i);
    *out = fl;
    *out_n = (int)n;
}

int scope_add_local(char *name, Type *ty, SourceLoc loc, int is_register)
{
    int off = scope_alloc_local(ty);
    scope_bind(name, ty, off, loc, is_register);
    return off;
}

int scope_frame_size(void)
{
    return -ss()->cur_offset;
}
