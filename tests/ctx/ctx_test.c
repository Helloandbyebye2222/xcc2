/* SPDX-License-Identifier: MIT */
/* Unit tests for XccCtx: lifetime, independence of two contexts used one
 * after another, and the arena cap test hook. */
#define _POSIX_C_SOURCE 200809L
#include "abi_sysv_amd64.h"
#include "arena.h"
#include "cpp/cpp.h"
#include "ctx.h"
#include "diag.h"
#include "sema_functab.h"
#include "sema_scope.h"
#include "sema_struct.h"
#include "sema_typedef.h"
#include "type.h"
#include "source.h"
#include "xmem.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static void test_tracked_heap(void)
{
    XccCtx *ctx = xcc_ctx_create();
    XccCtx *prev = xcc_ctx_enter(ctx);
    char *a = xcc_malloc(100);
    char *b = xcc_calloc(10, 10);
    char *c = xcc_malloc(5);
    FILE *f = xcc_fopen("/dev/null", "r");
    int i;

    CHECK(a && b && c && f);
    for (i = 0; i < 100; i++)
        CHECK(b[i] == 0);
    memset(a, 1, 100);
    a = xcc_realloc(a, 5000);
    CHECK(a && a[99] == 1);
    xcc_free(b);
    CHECK(ctx->heap_bytes == 5000 + 5);
    xcc_free(NULL);
    /* a, c and f stay live: xcc_ctx_free must release them (leak check) */
    xcc_ctx_enter(prev);
    xcc_ctx_free(ctx);

    /* a block is freed against its owner even if another context is current */
    ctx = xcc_ctx_create();
    prev = xcc_ctx_enter(ctx);
    a = xcc_malloc(64);
    {
        XccCtx *other = xcc_ctx_create();

        xcc_ctx_enter(other);
        xcc_free(a);
        CHECK(ctx->heap_bytes == 0 && other->heap_bytes == 0);
        xcc_ctx_enter(prev);
        xcc_ctx_free(other);
    }
    xcc_ctx_free(ctx);
}

static void test_arena_cap_fatal(void)
{
    XccCtx *ctx = xcc_ctx_create();
    XccCtx *prev = xcc_ctx_enter(ctx);
    FILE *quiet = quiet_stream(ctx);
    jmp_buf jb;
    volatile int fatal = 0;

    xcc_ctx_set_alloc_limit(ctx, 3 * (1 << 16));
    xcc_ctx_set_fatal_jmp(ctx, &jb);
    if (setjmp(jb) == 0) {
        int i;

        for (i = 0; i < 100; i++)
            (void)arena_alloc(1 << 15);
    } else {
        fatal = 1;
    }
    CHECK(fatal);
    CHECK(xcc_ctx_fatal_raised(ctx));
    xcc_ctx_enter(prev);
    xcc_ctx_free(ctx);
    fclose(quiet);
}

/* Preprocess a macro-heavy source that includes a header, with the tracked
 * heap capped at 'limit' bytes. A small cap makes diag_fatal fire somewhere
 * in the preprocessor with temporaries and files live; the context must
 * unwind and release everything. Returns 1 if the run was fatal. */
static const char CPP_SRC[] =
    "#include \"h.h\"\n"
    "#define A(x) x + x\n"
    "#define B(x) A(A(x))\n"
    "#define C(x) B(B(x))\n"
    "#if defined(C) && C(1) > 3\n"
    "int v = C(FROM_H(3));\n"
    "#else\n"
    "int w;\n"
    "#endif\n"
    "#define LIST(a, b, c, d, e) a b c d e\n"
    "int z = LIST(1, 2, 3, 4, 5);\n";

static int cpp_run(const char *dir, size_t limit, char *buf, size_t cap)
{
    XccCtx *ctx = xcc_ctx_create();
    XccCtx *prev = xcc_ctx_enter(ctx);
    FILE *volatile in = NULL;
    FILE *volatile out = NULL;
    FILE *quiet = quiet_stream(ctx);
    const char *quote[1];
    CppOptions opts;
    jmp_buf jb;
    volatile int fatal = 0;
    size_t n = 0;

    memset(&opts, 0, sizeof(opts));
    quote[0] = dir;
    opts.quote_dirs = quote;
    opts.quote_dir_count = 1;
    xcc_ctx_set_heap_limit(ctx, limit);
    xcc_ctx_set_fatal_jmp(ctx, &jb);
    if (setjmp(jb) == 0) {
        SourceFile *src;

        in = fmemopen((void *)CPP_SRC, sizeof(CPP_SRC) - 1, "r");
        out = tmpfile();
        src = source_read(in, "test.c");
        fclose(in);
        in = NULL;
        cpp_emit(cpp_create(src, &opts), out);
        fflush(out);
        rewind(out);
        n = fread(buf, 1, cap - 1, out);
    } else {
        fatal = 1;
    }
    buf[n] = 0;
    if (in)
        fclose(in);
    if (out)
        fclose(out);
    CHECK(xcc_ctx_fatal_raised(ctx) == fatal);
    CHECK(ctx->diag.nest_depth == 0);
    xcc_ctx_enter(prev);
    xcc_ctx_free(ctx);
    fclose(quiet);
    return fatal;
}

static void test_fatal_unwinds_cpp(void)
{
    char dir[] = "/tmp/xcc-ctx-XXXXXX";
    char path[64];
    char ref[4096], got[4096];
    FILE *h;
    size_t limit;
    int fatals = 0, completes = 0;

    CHECK(mkdtemp(dir) != NULL);
    snprintf(path, sizeof(path), "%s/h.h", dir);
    h = fopen(path, "w");
    CHECK(h != NULL);
    fputs("#define FROM_H(x) (x * 2)\n", h);
    fclose(h);

    CHECK(cpp_run(dir, 0, ref, sizeof(ref)) == 0);
    CHECK(strstr(ref, "int z = 1 2 3 4 5 ;") != NULL);

    for (limit = 1; limit < 400000; limit += 1 + limit / 48) {
        int fatal = cpp_run(dir, limit, got, sizeof(got));

        if (fatal) {
            fatals++;
        } else {
            completes++;
            CHECK(strcmp(got, ref) == 0);
        }
    }
    CHECK(fatals > 20);
    CHECK(completes > 5);
    printf("ctx: cpp fatal sweep: %d fatal, %d completed\n", fatals, completes);
    unlink(path);
    rmdir(dir);
}

/* Bind the same names in every table of the current context. */
static void bind_names(long value, Type *ty)
{
    SourceLoc loc = { 0 };

    typedef_bind("T", ty, loc);
    typedef_bind_enum_const("K", value, loc);
    struct_tag_forward("S", loc);
    functab_add("f", ty, 0, 0, loc);
    enter_scope();
    scope_add_local("v", ty, loc, 0);
}

static void test_sema_tables_per_context(void)
{
    XccCtx *a = xcc_ctx_create();
    XccCtx *b = xcc_ctx_create();
    XccCtx *prev = xcc_ctx_enter(a);
    Type *tag_a, *seen;
    long v = 0;

    bind_names(1, type_int());
    tag_a = struct_tag_lookup("S");

    xcc_ctx_enter(b);
    CHECK(!typedef_lookup("T"));
    CHECK(!typedef_enum_const("K", &v));
    CHECK(!struct_tag_lookup("S"));
    CHECK(!entity_find("f"));
    CHECK(!scope_lookup_binding("v"));
    CHECK(scope_frame_size() == 0);
    bind_names(2, type_char());

    xcc_ctx_enter(a);
    CHECK(typedef_lookup("T") == type_int());
    CHECK(typedef_enum_const("K", &v) && v == 1);
    CHECK(struct_tag_lookup("S") == tag_a);
    CHECK(entity_find("f") && entity_find("f")->ty == type_int());
    CHECK(scope_lookup("v", NULL, &seen) && seen == type_int());

    /* Releasing the arena leaves empty tables that can be used again. */
    arena_free_all();
    CHECK(!typedef_lookup("T"));
    CHECK(!struct_tag_lookup("S"));
    CHECK(!entity_find("f"));
    CHECK(!scope_lookup_binding("v"));
    CHECK(scope_frame_size() == 0);
    bind_names(3, type_int());
    CHECK(typedef_enum_const("K", &v) && v == 3);

    xcc_ctx_enter(b);
    CHECK(typedef_enum_const("K", &v) && v == 2);

    xcc_ctx_enter(prev);
    xcc_ctx_free(a);
    xcc_ctx_free(b);
}

int main(void)
{
    test_default_context();
    test_independent_state();
    test_arena_per_context();
    test_sema_tables_per_context();
    test_tracked_heap();
    test_arena_cap_fatal();
    test_fatal_unwinds_cpp();
    if (failures) {
        printf("%d ctx checks failed\n", failures);
        return 1;
    }
    printf("ctx: all checks passed\n");
    return 0;
}
