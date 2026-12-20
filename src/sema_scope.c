/* SPDX-License-Identifier: MIT */

/* sema_scope.c - Block scopes and stack-frame layout for locals. */
#include "sema_scope.h"
#include "sema_functab.h"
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
static Pool locals;             /* ScopeBinding, in declaration order */
static Pool frame_locals;       /* FrameLocal, in allocation order */
static Pool scopes;             /* size_t: binding count at scope entry */
static SymTab local_index;
static int tables_ready;
static int cur_offset; /* grows downward from the frame pointer, in bytes */

/* Open-addressing index from frame offset to frame_locals position + 1. */
static uint32_t *offset_index;
static size_t offset_index_cap;
static size_t offset_index_used;

static int promotable_scalar_type(Type *ty)
{
    int size = type_size(ty);

    return !type_is_volatile(ty) && type_is_scalar(ty) &&
           (size == 4 || size == 8 ||
            (size == 16 && type_is_floating(ty)));
}

static void scope_tables_init(void)
{
    pool_init(&locals, sizeof(ScopeBinding));
    pool_init(&frame_locals, sizeof(FrameLocal));
    pool_init(&scopes, sizeof(size_t));
    symtab_init(&local_index);
    offset_index = NULL;
    offset_index_cap = 0;
    offset_index_used = 0;
    tables_ready = 1;
}

void scope_init_translation_unit(void)
{
    scope_tables_init();
    cur_offset = 0;
}

void scope_reset(void)
{
    if (!tables_ready) {
        scope_tables_init();
    } else {
        symtab_pop_to(&local_index, 0);
        pool_truncate(&locals, 0);
        pool_truncate(&frame_locals, 0);
        pool_truncate(&scopes, 0);
        /* Keep a modest index for reuse; drop one a huge function grew. */
        if (offset_index_cap > 4096) {
            offset_index = NULL;
            offset_index_cap = 0;
        } else if (offset_index_cap) {
            memset(offset_index, 0, offset_index_cap * sizeof(*offset_index));
        }
        offset_index_used = 0;
    }
    cur_offset = 0;
}

void enter_scope(void)
{
    if (!tables_ready)
        scope_tables_init();
    *(size_t *)pool_push(&scopes) = pool_count(&locals);
}

void leave_scope(void)
{
    size_t start;

    if (!tables_ready || pool_count(&scopes) == 0)
        return;
    start = *(size_t *)pool_at(&scopes, pool_count(&scopes) - 1);
    pool_truncate(&scopes, pool_count(&scopes) - 1);
    symtab_pop_to(&local_index, start);
    pool_truncate(&locals, start);
}

/* Index of the innermost scope's first binding (0 outside any scope). */
static size_t scope_start(void)
{
    if (!tables_ready || pool_count(&scopes) == 0)
        return 0;
    return *(size_t *)pool_at(&scopes, pool_count(&scopes) - 1);
}

static ScopeBinding *binding_push(void)
{
    ScopeBinding *b;

    if (!tables_ready)
        scope_tables_init();
    b = pool_push(&locals);
    b->index = (int)(pool_count(&locals) - 1);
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
    return tables_ready ? symtab_lookup(&local_index, name) : NULL;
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

    if (!offset_index_cap)
        return NULL;
    i = offset_hash(offset) & (offset_index_cap - 1);
    while (offset_index[i]) {
        FrameLocal *fl = pool_at(&frame_locals, offset_index[i] - 1);

        if (fl->offset == offset)
            return fl;
        i = (i + 1) & (offset_index_cap - 1);
    }
    return NULL;
}

static void offset_index_insert(size_t pos)
{
    FrameLocal *fl = pool_at(&frame_locals, pos);
    size_t i = offset_hash(fl->offset) & (offset_index_cap - 1);

    while (offset_index[i]) {
        if (((FrameLocal *)pool_at(&frame_locals, offset_index[i] - 1))
                ->offset == fl->offset)
            return;                     /* first allocation keeps the slot */
        i = (i + 1) & (offset_index_cap - 1);
    }
    offset_index[i] = (uint32_t)(pos + 1);
    offset_index_used++;
}

static void offset_index_grow(void)
{
    size_t cap = offset_index_cap ? offset_index_cap * 2 : 64;

    offset_index = arena_alloc_zeroed(cap * sizeof(*offset_index));
    offset_index_cap = cap;
    offset_index_used = 0;
    for (size_t i = 0; i < pool_count(&frame_locals); i++)
        offset_index_insert(i);
}

/* Record a stack object so address_taken and promotability can be looked up
 * by offset later. */
static void frame_local_add(int offset, int size, Type *ty)
{
    FrameLocal *fl = pool_push(&frame_locals);

    *fl = (FrameLocal){
        .offset = offset,
        .size = size,
        .promotable_scalar = promotable_scalar_type(ty),
        .is_volatile = type_is_volatile(ty),
    };
    if ((offset_index_used + 1) * 2 > offset_index_cap)
        offset_index_grow();            /* reindexes every record, new one too */
    else
        offset_index_insert(pool_count(&frame_locals) - 1);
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
    cur_offset -= size;
    if (align > 1)
        cur_offset = align_down(cur_offset, align);
    frame_local_add(cur_offset, size, ty);
    return cur_offset;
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
    symtab_bind(&local_index, name, b);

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
    symtab_bind(&local_index, name, b);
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
    symtab_bind(&local_index, name, b);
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
    size_t n = tables_ready ? pool_count(&frame_locals) : 0;
    FrameLocal *fl = arena_alloc(n * sizeof(*fl));

    for (size_t i = 0; i < n; i++)
        fl[i] = *(FrameLocal *)pool_at(&frame_locals, i);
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
    return -cur_offset;
}
