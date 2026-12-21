/* SPDX-License-Identifier: MIT */
#ifndef XCC_SEMA_STATE_H
#define XCC_SEMA_STATE_H

/* Sema's per-context tables, embedded in XccCtx.
 *
 * Everything here points into the context's arena, so arena_free_all() zeroes
 * the whole of SemaState. A zeroed struct is not a usable table (a Pool needs
 * its record size), so each module initializes its part when `ready` is 0. */
#include "pool.h"
#include "symtab.h"

#include <stdint.h>

struct Function;
struct GlobalObject;
struct Node;
struct SwitchCtx;
struct Type;

typedef struct {
    int ready;
    Pool locals;        /* ScopeBinding, in declaration order */
    Pool frame_locals;  /* FrameLocal, in allocation order */
    Pool scopes;        /* size_t: binding count at scope entry */
    SymTab local_index;
    int cur_offset;     /* grows downward from the frame pointer, in bytes */
    /* Open-addressing index from frame offset to frame_locals position + 1. */
    uint32_t *offset_index;
    size_t offset_index_cap;
    size_t offset_index_used;
} SemaScopeState;

typedef struct {
    int ready;
    Pool entries;       /* ordinary identifiers, see sema_typedef.c */
    Pool scope_starts;
    SymTab name_index;
    int cur_depth;
} TypedefState;

typedef struct {
    int ready;
    Pool tags;          /* struct, union and enum tags */
    Pool scopes;
    SymTab tag_index;
} StructTagState;

typedef struct {
    int ready;
    Pool funcs;         /* FuncSym: file-scope functions and objects */
    SymTab func_index;
} FuncTabState;

/* The function sema is working on. Needs no initialization beyond zero. */
typedef struct {
    struct Type *cur_ret_ty;
    const char *cur_fname;
    struct Function *cur_fn;
    struct GlobalObject *block_static_objects;
    struct GlobalObject *block_static_tail;
    int next_block_static_id;
    int loop_depth;
    struct SwitchCtx *current_switch;   /* lives on sema's stack */
    struct Node *function_labels;
} SemaFnState;

typedef struct {
    FuncTabState functab;
    SemaFnState fn;
    SemaScopeState scope;
    TypedefState typedefs;
    StructTagState tags;
} SemaState;

#endif /* XCC_SEMA_STATE_H */
