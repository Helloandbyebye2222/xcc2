/* SPDX-License-Identifier: MIT */

/* ctx.c - Compiler context lifetime and the per-thread current context. */
#include "ctx.h"
#include "arena.h"
#include "xmem.h"

#include <stdint.h>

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

/* ---- tracked heap and files ------------------------------------------ */

/* Header in front of every xcc_malloc block. The size keeps the payload
 * 16-byte aligned on LP64. */
struct XccHeapHdr {
    XccHeapHdr *prev;
    XccHeapHdr *next;
    XccCtx *owner;
    size_t reserved;
};

struct XccFileNode {
    XccFileNode *next;
    FILE *file;
};

#define HDR_SIZE (sizeof(XccHeapHdr))

static void heap_link(XccCtx *ctx, XccHeapHdr *h, size_t n)
{
    h->owner = ctx;
    h->reserved = n;
    ctx->heap_bytes += n;
    h->prev = NULL;
    h->next = ctx->heap;
    if (ctx->heap)
        ctx->heap->prev = h;
    ctx->heap = h;
}

static int heap_over_limit(const XccCtx *ctx, size_t add)
{
    return ctx->heap_limit != 0 &&
           (add > ctx->heap_limit || ctx->heap_bytes > ctx->heap_limit - add);
}

static void heap_unlink(XccHeapHdr *h)
{
    h->owner->heap_bytes -= h->reserved;
    if (h->prev)
        h->prev->next = h->next;
    else
        h->owner->heap = h->next;
    if (h->next)
        h->next->prev = h->prev;
}

void *xcc_malloc(size_t n)
{
    XccCtx *ctx = xcc_ctx_current();
    XccHeapHdr *h;

    if (n > SIZE_MAX - HDR_SIZE || heap_over_limit(ctx, n))
        return NULL;
    h = malloc(HDR_SIZE + n);
    if (!h)
        return NULL;
    heap_link(ctx, h, n);
    return (char *)h + HDR_SIZE;
}

void *xcc_calloc(size_t count, size_t size)
{
    XccCtx *ctx = xcc_ctx_current();
    XccHeapHdr *h;
    size_t n;

    if (size != 0 && count > SIZE_MAX / size)
        return NULL;
    n = count * size;
    if (n > SIZE_MAX - HDR_SIZE || heap_over_limit(ctx, n))
        return NULL;
    h = calloc(1, HDR_SIZE + n);
    if (!h)
        return NULL;
    heap_link(ctx, h, n);
    return (char *)h + HDR_SIZE;
}

void *xcc_realloc(void *p, size_t n)
{
    XccHeapHdr *h, *q;
    XccCtx *owner;
    size_t old;

    if (!p)
        return xcc_malloc(n);
    if (n > SIZE_MAX - HDR_SIZE)
        return NULL;
    h = (XccHeapHdr *)((char *)p - HDR_SIZE);
    owner = h->owner;
    old = h->reserved;
    heap_unlink(h);
    if (heap_over_limit(owner, n)) {
        heap_link(owner, h, old);
        return NULL;
    }
    q = realloc(h, HDR_SIZE + n);
    if (!q) {
        heap_link(owner, h, old);
        return NULL;
    }
    heap_link(owner, q, n);
    return (char *)q + HDR_SIZE;
}

void xcc_free(void *p)
{
    XccHeapHdr *h;

    if (!p)
        return;
    h = (XccHeapHdr *)((char *)p - HDR_SIZE);
    heap_unlink(h);
    free(h);
}

FILE *xcc_fopen(const char *path, const char *mode)
{
    XccCtx *ctx = xcc_ctx_current();
    XccFileNode *node;
    FILE *f = fopen(path, mode);

    if (!f)
        return NULL;
    node = malloc(sizeof(*node));
    if (!node) {
        fclose(f);
        return NULL;
    }
    node->file = f;
    node->next = ctx->files;
    ctx->files = node;
    return f;
}

int xcc_fclose(FILE *f)
{
    XccCtx *ctx = xcc_ctx_current();
    XccFileNode **link = &ctx->files;

    while (*link && (*link)->file != f)
        link = &(*link)->next;
    if (*link) {
        XccFileNode *node = *link;

        *link = node->next;
        free(node);
    }
    return fclose(f);
}

void xcc_ctx_release_resources(XccCtx *ctx)
{
    while (ctx->heap) {
        XccHeapHdr *h = ctx->heap;

        ctx->heap = h->next;
        free(h);
    }
    ctx->heap_bytes = 0;
    while (ctx->files) {
        XccFileNode *node = ctx->files;

        ctx->files = node->next;
        fclose(node->file);
        free(node);
    }
}

void xcc_ctx_free(XccCtx *ctx)
{
    if (!ctx)
        return;
    if (tls_current == ctx)
        tls_current = NULL;
    if (tls_default == ctx)
        tls_default = NULL;
    xcc_ctx_release_resources(ctx);
    arena_release(&ctx->arena);
    free(ctx);
}

void xcc_ctx_set_fatal_jmp(XccCtx *ctx, jmp_buf *jb)
{
    ctx->fatal_jmp = jb;
}

int xcc_ctx_fatal_raised(const XccCtx *ctx)
{
    return ctx->fatal_raised;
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

void xcc_ctx_set_heap_limit(XccCtx *ctx, size_t bytes)
{
    ctx->heap_limit = bytes;
}
