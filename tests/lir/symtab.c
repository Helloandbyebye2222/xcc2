/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "arena.h"
#include "pool.h"
#include "symtab.h"

#include <stdio.h>
#include <string.h>

typedef struct { long a; char b; } Rec;

void test_pool_stable_addresses(void)
{
    enum { N = 5000 };
    static Rec *ptrs[N];
    Pool p;

    pool_init(&p, sizeof(Rec));
    CHECK_EQ(pool_count(&p), 0);
    for (int i = 0; i < N; i++) {
        Rec *r = pool_push(&p);
        CHECK(r->a == 0 && r->b == 0);      /* records come back zeroed */
        r->a = i;
        r->b = (char)(i & 0x7f);
        ptrs[i] = r;
    }
    CHECK_EQ(pool_count(&p), N);
    for (int i = 0; i < N; i++) {
        CHECK(ptrs[i] == pool_at(&p, (size_t)i));   /* nothing moved */
        CHECK_EQ(ptrs[i]->a, i);
        CHECK_EQ(ptrs[i]->b, i & 0x7f);
    }
}

void test_pool_truncate_reuse(void)
{
    Pool p;
    Rec *first;
    Rec *r;

    pool_init(&p, sizeof(Rec));
    for (int i = 0; i < 1000; i++) {
        r = pool_push(&p);
        r->a = i + 1;
    }
    first = pool_at(&p, 0);
    pool_truncate(&p, 300);
    CHECK_EQ(pool_count(&p), 300);
    pool_truncate(&p, 900);                 /* growing is a no-op */
    CHECK_EQ(pool_count(&p), 300);
    CHECK_EQ(((Rec *)pool_at(&p, 299))->a, 300);
    r = pool_push(&p);
    CHECK(r == pool_at(&p, 300));
    CHECK_EQ(r->a, 0);                      /* reused slot is re-zeroed */
    CHECK(first == pool_at(&p, 0));
    pool_truncate(&p, 0);
    CHECK_EQ(pool_count(&p), 0);
    r = pool_push(&p);
    CHECK(r == first);
}

void test_symtab_shadowing(void)
{
    SymTab t;
    int outer = 1, inner = 2, other = 3;
    size_t mark;

    symtab_init(&t);
    CHECK(symtab_lookup(&t, "x") == NULL);  /* empty table, no allocation */
    symtab_bind(&t, "x", &outer);
    symtab_bind(&t, "y", &other);
    CHECK(symtab_lookup(&t, "x") == &outer);
    mark = symtab_mark(&t);
    symtab_bind(&t, "x", &inner);
    CHECK(symtab_lookup(&t, "x") == &inner);
    CHECK(symtab_lookup(&t, "y") == &other);
    symtab_pop_to(&t, mark);
    CHECK(symtab_lookup(&t, "x") == &outer);
    CHECK(symtab_lookup(&t, "y") == &other);
    symtab_pop_to(&t, 0);
    CHECK(symtab_lookup(&t, "x") == NULL);
    CHECK(symtab_lookup(&t, "y") == NULL);
    symtab_bind(&t, "x", &inner);           /* slot is reusable after pop */
    CHECK(symtab_lookup(&t, "x") == &inner);
}

void test_symtab_nested_scopes(void)
{
    SymTab t;
    int v[4] = {0, 1, 2, 3};
    size_t m1, m2;

    symtab_init(&t);
    symtab_bind(&t, "n", &v[0]);
    m1 = symtab_mark(&t);
    symtab_bind(&t, "n", &v[1]);
    symtab_bind(&t, "n", &v[2]);            /* same name twice in a scope */
    m2 = symtab_mark(&t);
    symtab_bind(&t, "n", &v[3]);
    CHECK(symtab_lookup(&t, "n") == &v[3]);
    symtab_pop_to(&t, m2);
    CHECK(symtab_lookup(&t, "n") == &v[2]);
    symtab_pop_to(&t, m1);
    CHECK(symtab_lookup(&t, "n") == &v[0]);
    symtab_pop_to(&t, 99);                  /* above the count: no-op */
    CHECK(symtab_lookup(&t, "n") == &v[0]);
}

/* Many names force resizes; names that collide in the low bits must still
 * resolve to their own bindings, and a pop must not disturb other names. */
void test_symtab_many_names(void)
{
    enum { N = 100000 };
    static int vals[N];
    SymTab t;
    char name[32];
    size_t mark;

    symtab_init(&t);
    for (int i = 0; i < N; i++) {
        sprintf(name, "id_%d", i);
        symtab_bind(&t, arena_strdup(name), &vals[i]);
    }
    for (int i = 0; i < N; i += 7) {
        sprintf(name, "id_%d", i);
        CHECK(symtab_lookup(&t, name) == &vals[i]);
    }
    CHECK(symtab_lookup(&t, "id_100000") == NULL);
    CHECK(symtab_lookup(&t, "id_") == NULL);
    mark = symtab_mark(&t);
    symtab_bind(&t, "id_5", &vals[6]);
    CHECK(symtab_lookup(&t, "id_5") == &vals[6]);
    symtab_pop_to(&t, mark);
    CHECK(symtab_lookup(&t, "id_5") == &vals[5]);
    symtab_pop_to(&t, 0);
    for (int i = 0; i < N; i += 997) {
        sprintf(name, "id_%d", i);
        CHECK(symtab_lookup(&t, name) == NULL);
    }
}
