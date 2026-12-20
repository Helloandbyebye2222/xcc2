/* SPDX-License-Identifier: MIT */

/* ast_const_prop.c - AST-level constant propagation for scalar locals.
 *
 * Tracks locals with a known constant value and drops those bindings at
 * control-flow joins such as if, loops, switch, and labels. */
#include "ast_const_prop.h"

#include "ast_const_fold.h"
#include "diag.h"
#include "pool.h"
#include "type.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    int offset;
    long val;
} Bind;

/* Live bindings, plus a stack of saved copies for control-flow joins. Both
 * are pools, so neither has a fixed capacity and nothing large sits on the C
 * stack. The saved stack is truncated back by bind_snap_drop(). */
static Pool binds;
static Pool saved;
/* Frame offsets (sorted) of locals whose address is taken anywhere in the
 * current function. Such a local can be changed through a pointer, by a
 * callee, or inside a loop, so it never gets a constant binding. */
static Pool taken;
static int pools_ready;
static int scope_start;

typedef struct {
    size_t base; /* first entry of this snapshot in `saved` */
    size_t n;    /* live bindings when it was taken */
    int scope;
} BindSnap;

#define NBINDS ((int)pool_count(&binds))
#define BIND(i) ((Bind *)pool_at(&binds, (size_t)(i)))

static void bind_snapshot(BindSnap *s)
{
    s->base = pool_count(&saved);
    s->n = pool_count(&binds);
    s->scope = scope_start;
    for (size_t i = 0; i < s->n; i++)
        *(Bind *)pool_push(&saved) = *(Bind *)pool_at(&binds, i);
}

/* Reinstate the snapshot. It stays on the saved stack so it can be restored
 * again (ND_IF restores after each arm); bind_snap_drop() releases it. */
static void bind_restore(const BindSnap *s)
{
    pool_truncate(&binds, 0);
    for (size_t i = 0; i < s->n; i++)
        *(Bind *)pool_push(&binds) = *(Bind *)pool_at(&saved, s->base + i);
    scope_start = s->scope;
}

static void bind_snap_drop(const BindSnap *s)
{
    pool_truncate(&saved, s->base);
}

void ast_const_prop_reset(void)
{
    pools_ready = 0;
    scope_start = 0;
}

static void bind_clear(void)
{
    if (!pools_ready) {
        pool_init(&binds, sizeof(Bind));
        pool_init(&saved, sizeof(Bind));
        pool_init(&taken, sizeof(int));
        pools_ready = 1;
    }
    pool_truncate(&binds, 0);
    pool_truncate(&saved, 0);
    pool_truncate(&taken, 0);
    scope_start = 0;
}

static void bind_enter_scope(void)
{
    scope_start = NBINDS;
}

static void bind_leave_scope(void)
{
    pool_truncate(&binds, (size_t)scope_start);
}

static void bind_clear_offset(int offset)
{
    for (int i = 0; i < NBINDS; i++) {
        if (BIND(i)->offset == offset) {
            *BIND(i) = *BIND(NBINDS - 1);
            pool_truncate(&binds, (size_t)NBINDS - 1);
            return;
        }
    }
}

static int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a;
    int y = *(const int *)b;

    return (x > y) - (x < y);
}

static int offset_is_address_taken(int offset)
{
    size_t n = pool_count(&taken);

    return n && bsearch(&offset, pool_at(&taken, 0), n, sizeof(int),
                        cmp_int) != NULL;
}

static void taken_collect(const Function *fn)
{
    size_t n;

    for (int i = 0; i < fn->nframe_locals; i++)
        if (fn->frame_locals[i].address_taken)
            *(int *)pool_push(&taken) = fn->frame_locals[i].offset;
    n = pool_count(&taken);
    if (n > 1)
        qsort(pool_at(&taken, 0), n, sizeof(int), cmp_int);
}

static void bind_set(int offset, long val)
{
    Bind *b;

    bind_clear_offset(offset);
    if (offset_is_address_taken(offset))
        return;
    b = pool_push(&binds);
    b->offset = offset;
    b->val = val;
}

static int bind_get(int offset, long *out)
{
    for (int i = NBINDS - 1; i >= 0; i--) {
        if (BIND(i)->offset == offset) {
            *out = BIND(i)->val;
            return 1;
        }
    }
    return 0;
}

static int is_integer_const(Node *n, long *out)
{
    if (!n || n->kind != ND_NUM || !type_is_integer(n->ty))
        return 0;
    *out = n->val;
    return 1;
}

static int prop_expr(Node **np, int rvalue, int allow_subst);

static int prop_expr_rvalue(Node **np)
{
    return prop_expr(np, 1, 1);
}

static int prop_expr_list(Node **head, int allow_subst)
{
    int changed = 0;

    for (Node **np = head; *np; np = &(*np)->next)
        changed |= prop_expr(np, 1, allow_subst);
    return changed;
}

static void invalidate_all_binds(void)
{
    pool_truncate(&binds, 0);
}

static void invalidate_assigned_in_expr_impl(Node *n);

static void invalidate_assigned_in_expr(Node *n)
{
    if (!diag_nest_enter(n ? n->loc : (SourceLoc){0}))
        return;
    invalidate_assigned_in_expr_impl(n);
    diag_nest_leave();
}

static void invalidate_assigned_in_expr_impl(Node *n)
{
    if (!n)
        return;

    switch (n->kind) {
    case ND_ASSIGN:
        if (n->lhs && n->lhs->kind == ND_VAR &&
            type_is_integer(n->lhs->ty))
            bind_clear_offset(n->lhs->offset);
        else if (n->lhs && n->lhs->kind == ND_DEREF)
            invalidate_all_binds();
        invalidate_assigned_in_expr(n->lhs);
        invalidate_assigned_in_expr(n->rhs);
        return;
    case ND_BINOP:
    case ND_LOGAND:
    case ND_LOGOR:
        invalidate_assigned_in_expr(n->lhs);
        invalidate_assigned_in_expr(n->rhs);
        return;
    case ND_COND:
        invalidate_assigned_in_expr(n->cond);
        invalidate_assigned_in_expr(n->then_expr);
        invalidate_assigned_in_expr(n->else_expr);
        return;
    case ND_INIT_LIST:
        for (Node *e = n->body; e; e = e->next)
            invalidate_assigned_in_expr(e);
        return;
    case ND_CALL:
        invalidate_assigned_in_expr(n->callee);
        for (Node *a = n->args; a; a = a->next)
            invalidate_assigned_in_expr(a);
        return;
    case ND_POS:
    case ND_NEG:
    case ND_BITNOT:
    case ND_NOT:
    case ND_PREINC:
    case ND_PREDEC:
    case ND_POSTINC:
    case ND_POSTDEC:
    case ND_DEREF:
    case ND_CAST:
    case ND_ADDR:
        invalidate_assigned_in_expr(n->operand);
        if (n->kind == ND_PREINC || n->kind == ND_PREDEC ||
            n->kind == ND_POSTINC || n->kind == ND_POSTDEC) {
            if (n->operand && n->operand->kind == ND_VAR &&
                type_is_integer(n->operand->ty))
                bind_clear_offset(n->operand->offset);
            else if (n->operand && n->operand->kind == ND_DEREF)
                invalidate_all_binds();
        }
        return;
    default:
        return;
    }
}

static void invalidate_assigned_in_stmt(Node *s);

static void invalidate_assigned_in_list(Node *body)
{
    for (Node *s = body; s; s = s->next)
        invalidate_assigned_in_stmt(s);
}

static void invalidate_assigned_in_stmt_impl(Node *s);

static void invalidate_assigned_in_stmt(Node *s)
{
    if (!diag_nest_enter(s ? s->loc : (SourceLoc){0}))
        return;
    invalidate_assigned_in_stmt_impl(s);
    diag_nest_leave();
}

static void invalidate_assigned_in_stmt_impl(Node *s)
{
    if (!s)
        return;

    switch (s->kind) {
    case ND_DECL:
        if (type_is_integer(s->ty))
            bind_clear_offset(s->offset);
        invalidate_assigned_in_expr(s->init);
        return;
    case ND_EXPR_STMT:
    case ND_RETURN:
        invalidate_assigned_in_expr(s->operand);
        return;
    case ND_BLOCK:
        invalidate_assigned_in_list(s->body);
        return;
    case ND_IF:
        invalidate_assigned_in_expr(s->cond);
        invalidate_assigned_in_stmt(s->then_body);
        invalidate_assigned_in_stmt(s->else_body);
        return;
    case ND_WHILE:
    case ND_DO_WHILE:
        invalidate_assigned_in_expr(s->cond);
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_FOR:
        invalidate_assigned_in_expr(s->init);
        invalidate_assigned_in_expr(s->cond);
        invalidate_assigned_in_expr(s->step);
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_SWITCH:
        invalidate_assigned_in_expr(s->cond);
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_CASE:
        invalidate_assigned_in_expr(s->operand);
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_DEFAULT:
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_LABEL:
        invalidate_assigned_in_stmt(s->then_body);
        return;
    case ND_GOTO:
        return;
    default:
        return;
    }
}

static int prop_stmt_loop(Node *s);

static int prop_stmt_loop_list(Node *body)
{
    int changed = 0;

    for (Node *s = body; s; s = s->next)
        changed |= prop_stmt_loop(s);
    return changed;
}

static int prop_stmt_loop_impl(Node *s);

static int prop_stmt_loop(Node *s)
{
    int r;

    if (!diag_nest_enter(s ? s->loc : (SourceLoc){0}))
        return 0;
    r = prop_stmt_loop_impl(s);
    diag_nest_leave();
    return r;
}

static int prop_stmt_loop_impl(Node *s)
{
    int changed = 0;

    if (!s)
        return 0;

    switch (s->kind) {
    case ND_DECL:
        if (s->init && s->init->kind == ND_INIT_LIST) {
            for (Node **p = &s->init->body; *p; p = &(*p)->next)
                changed |= prop_expr(p, 1, 0);
        } else
            changed |= prop_expr(&s->init, 1, 0);
        return changed;
    case ND_RETURN:
    case ND_EXPR_STMT:
        changed |= prop_expr(&s->operand, 1, 0);
        return changed;
    case ND_IF:
        changed |= prop_expr(&s->cond, 1, 0);
        changed |= prop_stmt_loop(s->then_body);
        changed |= prop_stmt_loop(s->else_body);
        return changed;
    case ND_BLOCK:
        bind_enter_scope();
        changed |= prop_stmt_loop_list(s->body);
        bind_leave_scope();
        return changed;
    case ND_WHILE:
    case ND_DO_WHILE:
    case ND_FOR:
        changed |= prop_expr(&s->init, 1, 0);
        changed |= prop_expr(&s->cond, 1, 0);
        changed |= prop_expr(&s->step, 1, 0);
        changed |= prop_stmt_loop(s->then_body);
        return changed;
    case ND_SWITCH:
        changed |= prop_expr(&s->cond, 1, 0);
        changed |= prop_stmt_loop(s->then_body);
        return changed;
    case ND_CASE:
        changed |= prop_expr(&s->operand, 1, 0);
        changed |= prop_stmt_loop(s->then_body);
        return changed;
    case ND_DEFAULT:
        changed |= prop_stmt_loop(s->then_body);
        return changed;
    case ND_LABEL:
        return prop_stmt_loop(s->then_body);
    case ND_GOTO:
        return 0;
    case ND_BREAK:
    case ND_CONTINUE:
        return 0;
    default:
        return 0;
    }
}

static int prop_expr_impl(Node **np, int rvalue, int allow_subst);

static int prop_expr(Node **np, int rvalue, int allow_subst)
{
    int r;

    if (!diag_nest_enter(*np ? (*np)->loc : (SourceLoc){0}))
        return 0;
    r = prop_expr_impl(np, rvalue, allow_subst);
    diag_nest_leave();
    return r;
}

static int prop_expr_impl(Node **np, int rvalue, int allow_subst)
{
    Node *n = *np;
    int changed = 0;
    long v;

    if (!n)
        return 0;

    changed |= ast_const_fold_expr(np);
    n = *np;
    if (!n)
        return changed;

    if (rvalue && allow_subst && n->kind == ND_VAR &&
        type_is_integer(n->ty) && !type_is_volatile(n->ty) &&
        bind_get(n->offset, &v)) {
        Node *subst = node_num(v, n->loc);

        subst->ty = n->ty;
        subst->next = n->next;
        if (type_is_long(n->ty))
            subst->has_long_suffix = 1;
        *np = subst;
        return 1;
    }

    switch (n->kind) {
    case ND_BINOP:
        changed |= prop_expr(&n->lhs, 1, allow_subst);
        changed |= prop_expr(&n->rhs, 1, allow_subst);
        return changed;
    case ND_LOGAND:
    case ND_LOGOR:
        changed |= prop_expr(&n->lhs, 1, allow_subst);
        changed |= prop_expr(&n->rhs, 1, 0);
        return changed;
    case ND_COND:
        changed |= prop_expr(&n->cond, 1, allow_subst);
        changed |= prop_expr(&n->then_expr, 1, 0);
        changed |= prop_expr(&n->else_expr, 1, 0);
        return changed;
    case ND_INIT_LIST:
        for (Node **p = &n->body; *p; p = &(*p)->next)
            changed |= prop_expr(p, 1, allow_subst);
        return changed;
    case ND_POS:
    case ND_NEG:
    case ND_BITNOT:
    case ND_NOT:
    case ND_DEREF:
    case ND_CAST:
        changed |= prop_expr(&n->operand, 1, allow_subst);
        return changed;
    case ND_PREINC:
    case ND_PREDEC:
    case ND_POSTINC:
    case ND_POSTDEC:
        changed |= prop_expr(&n->operand, 0, 0);
        if (allow_subst && n->operand && n->operand->kind == ND_VAR &&
            type_is_integer(n->operand->ty) &&
            !type_is_volatile(n->operand->ty)) {
            long v;
            long step = (n->kind == ND_PREINC || n->kind == ND_POSTINC) ? 1 : -1;
            int is_post = n->kind == ND_POSTINC || n->kind == ND_POSTDEC;

            if (bind_get(n->operand->offset, &v)) {
                long nv = v + step;
                Node *subst;

                bind_set(n->operand->offset, nv);
                subst = node_num(is_post ? v : nv, n->loc);
                subst->ty = n->ty;
                subst->next = n->next;
                *np = subst;
                return 1;
            }
            bind_clear_offset(n->operand->offset);
        }
        return changed;
    case ND_ADDR:
        changed |= prop_expr(&n->operand, 0, 0);
        if (n->operand && n->operand->kind == ND_VAR &&
            type_is_integer(n->operand->ty))
            bind_clear_offset(n->operand->offset);
        return changed;
    case ND_ASSIGN:
        if (n->lhs && n->lhs->kind == ND_DEREF)
            invalidate_all_binds();
        changed |= prop_expr(&n->rhs, 1, allow_subst);
        if (n->is_compound_assign) {
            if (n->lhs && n->lhs->kind == ND_VAR &&
                type_is_integer(n->lhs->ty))
                bind_clear_offset(n->lhs->offset);
            return changed;
        }
        if (allow_subst && n->lhs && n->lhs->kind == ND_VAR &&
            type_is_integer(n->lhs->ty) && !type_is_volatile(n->lhs->ty)) {
            if (is_integer_const(n->rhs, &v))
                bind_set(n->lhs->offset, v);
            else
                bind_clear_offset(n->lhs->offset);
        }
        return changed;
    case ND_CALL:
        changed |= prop_expr(&n->callee, 1, 0);
        return prop_expr_list(&n->args, 0);
    case ND_NUM:
    case ND_STRING:
    case ND_VAR:
        return changed;
    default:
        return changed;
    }
}

static int prop_stmt(Node *s);

static int prop_stmt_list(Node *body)
{
    int changed = 0;

    for (Node *s = body; s; s = s->next)
        changed |= prop_stmt(s);
    return changed;
}

static int prop_stmt_impl(Node *s);

static int prop_stmt(Node *s)
{
    int r;

    if (!diag_nest_enter(s ? s->loc : (SourceLoc){0}))
        return 0;
    r = prop_stmt_impl(s);
    diag_nest_leave();
    return r;
}

static int prop_stmt_impl(Node *s)
{
    int changed = 0;
    long v;

    if (!s)
        return 0;

    switch (s->kind) {
    case ND_DECL:
        if (s->init && s->init->kind == ND_INIT_LIST) {
            for (Node **p = &s->init->body; *p; p = &(*p)->next)
                changed |= prop_expr_rvalue(p);
        } else {
            changed |= prop_expr_rvalue(&s->init);
            if (type_is_integer(s->ty) && !type_is_volatile(s->ty)) {
                if (is_integer_const(s->init, &v))
                    bind_set(s->offset, v);
            }
        }
        return changed;
    case ND_RETURN:
    case ND_EXPR_STMT:
        changed |= prop_expr_rvalue(&s->operand);
        return changed;
    case ND_IF: {
        BindSnap snap;

        bind_snapshot(&snap);
        changed |= prop_expr_rvalue(&s->cond);
        changed |= prop_stmt(s->then_body);
        bind_restore(&snap);
        changed |= prop_stmt(s->else_body);
        bind_restore(&snap);
        bind_snap_drop(&snap);
        invalidate_assigned_in_stmt(s->then_body);
        invalidate_assigned_in_stmt(s->else_body);
        return changed;
    }
    case ND_WHILE:
    case ND_DO_WHILE:
        changed |= prop_expr(&s->cond, 1, 0);
        {
            BindSnap snap;

            bind_snapshot(&snap);
            bind_enter_scope();
            changed |= prop_stmt_loop(s->then_body);
            bind_leave_scope();
            bind_restore(&snap);
            bind_snap_drop(&snap);
        }
        invalidate_assigned_in_stmt(s);
        return changed;
    case ND_FOR:
        changed |= prop_expr(&s->init, 1, 0);
        changed |= prop_expr(&s->cond, 1, 0);
        changed |= prop_expr(&s->step, 1, 0);
        {
            BindSnap snap;

            bind_snapshot(&snap);
            bind_enter_scope();
            changed |= prop_stmt_loop(s->then_body);
            bind_leave_scope();
            bind_restore(&snap);
            bind_snap_drop(&snap);
        }
        invalidate_assigned_in_stmt(s);
        return changed;
    case ND_SWITCH:
        changed |= prop_expr_rvalue(&s->cond);
        {
            BindSnap snap;

            bind_snapshot(&snap);
            bind_enter_scope();
            changed |= prop_stmt_loop(s->then_body);
            bind_leave_scope();
            bind_restore(&snap);
            bind_snap_drop(&snap);
        }
        invalidate_assigned_in_stmt(s->then_body);
        return changed;
    case ND_LABEL:
        return prop_stmt(s->then_body);
    case ND_GOTO:
        return 0;
    case ND_BLOCK:
        changed |= prop_stmt_list(s->body);
        return changed;
    default:
        return 0;
    }
}

int ast_const_prop_function(Function *fn)
{
    if (!fn || !fn->body || fn->has_goto)
        return 0;
    bind_clear();
    taken_collect(fn);
    return prop_stmt_list(fn->body);
}
