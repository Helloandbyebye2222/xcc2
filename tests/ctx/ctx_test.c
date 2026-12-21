/* SPDX-License-Identifier: MIT */
/* Unit tests for XccCtx: lifetime, independence of two contexts used one
 * after another, and the arena cap test hook. */
#include "abi_sysv_amd64.h"
#include "arena.h"
#include "ctx.h"
#include "diag.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c)                                                          \
    do {                                                                  \
        if (!(c)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);           \
            failures++;                                                   \
        }                                                                 \
    } while (0)

/* Send diagnostics to a scratch file so the test output stays readable. */
static FILE *quiet_stream(XccCtx *ctx)
{
    FILE *f = tmpfile();

    ctx->diag.out = f;
    return f;
}

static void test_default_context(void)
{
    XccCtx *def = xcc_ctx_current();

    CHECK(def != NULL);
    CHECK(xcc_ctx_current() == def);
    CHECK(diag_errors() == 0);
    xcc_ctx_free_default();
}

static void test_independent_state(void)
{
    XccCtx *a = xcc_ctx_create();
    XccCtx *b = xcc_ctx_create();
    FILE *fa, *fb;
    XccCtx *prev;

    CHECK(a && b && a != b);
    fa = quiet_stream(a);
    fb = quiet_stream(b);

    prev = xcc_ctx_enter(a);
    diag_error("first");
    diag_error("second");
    diag_set_warn_enabled(W_LARGE_STRUCT, 0);
    abi_compat_set(ABI_COMPAT_GCC_4_3);
    CHECK(diag_errors() == 2);
    CHECK(!diag_warn_enabled(W_LARGE_STRUCT));
    CHECK(abi_compat_get() == ABI_COMPAT_GCC_4_3);

    xcc_ctx_enter(b);
    CHECK(diag_errors() == 0);
    CHECK(diag_warn_enabled(W_LARGE_STRUCT));
    CHECK(abi_compat_get() == ABI_COMPAT_CURRENT);
    diag_error("only b");
    CHECK(diag_errors() == 1);

    xcc_ctx_enter(a);
    CHECK(diag_errors() == 2);
    xcc_ctx_enter(prev);

    xcc_ctx_free(a);
    xcc_ctx_free(b);
    fclose(fa);
    fclose(fb);
}

static void test_arena_per_context(void)
{
    XccCtx *a = xcc_ctx_create();
    XccCtx *prev = xcc_ctx_enter(a);
    char *s = arena_strdup("hello");
    char *big = arena_alloc(1 << 20);

    CHECK(strcmp(s, "hello") == 0);
    memset(big, 7, 1 << 20);
    CHECK(a->arena.total >= (size_t)(1 << 20));
    arena_free_all();
    CHECK(a->arena.head == NULL && a->arena.total == 0);
    s = arena_strdup("again");
    CHECK(strcmp(s, "again") == 0);
    xcc_ctx_enter(prev);
    xcc_ctx_free(a);
}

int main(void)
{
    test_default_context();
    test_independent_state();
    test_arena_per_context();
    if (failures) {
        printf("%d ctx checks failed\n", failures);
        return 1;
    }
    printf("ctx: all checks passed\n");
    return 0;
}
