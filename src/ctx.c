/* SPDX-License-Identifier: MIT */

/* ctx.c - Compiler context lifetime and the per-thread current context. */
#include "ctx.h"
#include "arena.h"

#include <stdlib.h>
#include <string.h>

static _Thread_local XccCtx *tls_current;
static _Thread_local XccCtx *tls_default;

XccCtx *xcc_ctx_create(void)
{
    XccCtx *ctx = calloc(1, sizeof(*ctx));

    if (!ctx)
        return NULL;
    diag_state_init(&ctx->diag);
    return ctx;
}

void xcc_ctx_free(XccCtx *ctx)
{
    if (!ctx)
        return;
    if (tls_current == ctx)
        tls_current = NULL;
    if (tls_default == ctx)
        tls_default = NULL;
    arena_release(&ctx->arena);
    free(ctx);
}

XccCtx *xcc_ctx_enter(XccCtx *ctx)
{
    XccCtx *prev = tls_current;

    tls_current = ctx;
    return prev;
}

XccCtx *xcc_ctx_current(void)
{
    if (tls_current)
        return tls_current;
    if (!tls_default) {
        tls_default = xcc_ctx_create();
        if (!tls_default) {
            /* Nothing to report through: diagnostics live in the context. */
            fputs("xcc: error: out of memory\n", stderr);
            exit(1);
        }
    }
    return tls_default;
}

void xcc_ctx_free_default(void)
{
    if (tls_default)
        xcc_ctx_free(tls_default);
}

void xcc_ctx_set_alloc_limit(XccCtx *ctx, size_t bytes)
{
    ctx->arena.limit = bytes;
}
