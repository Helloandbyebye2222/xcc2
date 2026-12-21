/* SPDX-License-Identifier: MIT */
#ifndef XCC_CTX_H
#define XCC_CTX_H

#include "diag.h"

#include <stddef.h>
#include <stdio.h>

/* XccCtx - everything one compiler instance owns.
 *
 * Phase C1 moves the arena and the diagnostics state in; later phases move
 * the sema tables, parser and lexer state. Code reaches the context through
 * xcc_ctx_current(), so function signatures do not change.
 *
 * Until phase C3 the remaining compiler state is still process-global: two
 * contexts may be used one after another on a thread, not at the same time.
 *
 * If no context has been entered on the calling thread, a per-thread default
 * context is created on first use. The driver, the unit tests and any code
 * that has not been converted keep working through it. */

typedef struct XccCtx XccCtx;

typedef struct ArenaBlock ArenaBlock;

typedef struct {
    ArenaBlock *head;   /* newest block first */
    size_t total;       /* bytes obtained from malloc for blocks */
    size_t limit;       /* 0 = unlimited; test hook, see below */
} XccArena;

/* Free every block of one arena (arena.c). Used by xcc_ctx_free(). */
void arena_release(XccArena *a);

typedef struct {
    const char *name;
    int default_enabled;
    int enabled;
    int as_error;
    int error_suppress; /* -Wno-error=<name> under global -Werror */
    int in_wall;        /* enabled by -Wall */
} DiagWarnOpt;

typedef struct {
    int error_count;
    int warning_count;
    int nest_depth;     /* recursion guard, see diag_nest_enter() */
    int nest_reported;
    int warn_error_global;
    DiagWarnOpt warn_opts[W_COUNT];
    FILE *out;          /* where diagnostics go; stderr by default */
    int colors_inited;
    const char *sgr_reset;
    const char *sgr_bold;
    const char *sgr_error;
    const char *sgr_warning;
    const char *sgr_note;
} XccDiagState;

struct XccCtx {
    XccArena arena;
    XccDiagState diag;
    int abi_compat;     /* AbiCompat; kept as int to avoid a header cycle */
};

/* Create a context with its own empty arena and default diagnostics options.
 * Returns NULL if memory is exhausted. */
XccCtx *xcc_ctx_create(void);

/* Release the context and everything allocated from its arena. If ctx is the
 * current context of this thread, the thread falls back to its default. */
void xcc_ctx_free(XccCtx *ctx);

/* Make ctx the current context of the calling thread. Returns the previously
 * entered context (NULL if none), so callers can restore it. Passing NULL
 * leaves the thread on its default context. */
XccCtx *xcc_ctx_enter(XccCtx *ctx);

/* The context code should use: the entered one, else the thread's default. */
XccCtx *xcc_ctx_current(void);

/* Free the calling thread's default context, if it was ever created. */
void xcc_ctx_free_default(void);

/* Test hook: cap the bytes the arena may obtain from malloc (0 = no cap).
 * Going over the cap is reported like running out of memory. */
void xcc_ctx_set_alloc_limit(XccCtx *ctx, size_t bytes);

/* Implemented in diag.c: fill a diagnostics state with default options. */
void diag_state_init(XccDiagState *d);

#endif /* XCC_CTX_H */
