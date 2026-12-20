/* SPDX-License-Identifier: MIT */

/* classify_test.c - unit test for abi_classify_record (psABI 3.2.3).
 *
 * Builds record types directly and checks the per-eightbyte class table:
 * the examples from the System V AMD64 classification rules, including
 * unions, nesting, bit-fields, arrays, long double and register exhaustion. */
#include "abi_sysv_amd64.h"
#include "arena.h"
#include "type.h"
#include <stdio.h>
#include <string.h>

#define MAXM 8

static int failures;
static int checks;

static Type *rec(int is_union, int n, Type **tys)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    Member *m = arena_alloc_zeroed(sizeof(Member) * (size_t)n);

    for (int i = 0; i < n; i++)
        m[i].ty = tys[i];
    t->kind = is_union ? TY_UNION : TY_STRUCT;
    t->is_complete = 1;
    t->members = m;
    t->nmembers = n;
    type_struct_layout(t);
    return t;
}

static Type *st(int n, Type *a, Type *b, Type *c, Type *d)
{
    Type *v[4] = { a, b, c, d };
    return rec(0, n, v);
}

static Type *un(Type *a, Type *b)
{
    Type *v[2] = { a, b };
    return rec(1, 2, v);
}

static Type *bits(Type *first, int width)
{
    Type *t = st(2, first, type_int(), NULL, NULL);

    t->members[1].is_bitfield = 1;
    t->members[1].bit_width = width;
    type_struct_layout(t);
    return t;
}

/* Return kind and stack alignment of a record (A5). */
static void expect_ret(const char *name, Type *ty, AbiRetKind want)
{
    AbiRetPlan p;

    abi_ret_plan(ty, &p);
    checks++;
    if (p.kind != want) {
        printf("FAIL ret %s: got %d want %d\n", name, (int)p.kind, (int)want);
        failures++;
    }
}

static void expect_align(const char *name, Type *ty, int want)
{
    checks++;
    if (abi_stack_arg_align(ty) != want) {
        printf("FAIL align %s: got %d want %d\n", name,
               abi_stack_arg_align(ty), want);
        failures++;
    }
}

/* expect: 'M' memory, or 1-2 chars of 'I'/'S' per eightbyte */
static void expect(const char *name, Type *ty, const char *want)
{
    AbiRecordPlan p;
    char got[4] = "";
    int n = 0;

    abi_classify_record(ty, &p);
    checks++;
    if (p.memory) {
        got[0] = 'M';
    } else {
        for (int i = 0; i < p.neb; i++)
            got[n++] = p.cls[i] == ABI_CLASS_INTEGER ? 'I' : 'S';
        got[n] = 0;
    }
    if (strcmp(got, want) != 0 ||
        (!p.memory && p.ngpr + p.nsse != p.neb)) {
        printf("FAIL %s: got %s want %s\n", name, got, want);
        failures++;
    }
}

int main(void)
{
    Type *f = type_float(), *d = type_double(), *l = type_long();
    Type *i = type_int(), *c = type_char(), *ld = type_long_double();
    AbiRecordPlan p;

    expect("{float}", st(1, f, 0, 0, 0), "S");
    expect("{float,float}", st(2, f, f, 0, 0), "S");
    expect("{float,float,float}", st(3, f, f, f, 0), "SS");
    expect("{float x4}", st(4, f, f, f, f), "SS");
    expect("float[5]", type_array(f, 5), "M");
    expect("{double}", st(1, d, 0, 0, 0), "S");
    expect("{double,double}", st(2, d, d, 0, 0), "SS");
    expect("{double,float}", st(2, d, f, 0, 0), "SS");
    expect("{int,float}", st(2, i, f, 0, 0), "I");
    expect("{char[3],float}", st(2, type_array(c, 3), f, 0, 0), "I");
    expect("{long,double}", st(2, l, d, 0, 0), "IS");
    expect("{double,long}", st(2, d, l, 0, 0), "SI");
    expect("union{int;float}", un(i, f), "I");
    expect("union{double;long}", un(d, l), "I");
    expect("union{float;double}", un(f, d), "S");
    expect("{{float,float},{float,int}}",
           st(2, st(2, f, f, 0, 0), st(2, f, i, 0, 0), 0, 0), "SI");
    expect("{double[2]}", st(1, type_array(d, 2), 0, 0, 0), "SS");
    expect("{float,bitfield}", bits(f, 5), "I");
    expect("{double,bitfield}", bits(d, 5), "SI");
    expect("{long double}", st(1, ld, 0, 0, 0), "M");
    expect("{double,long double}", st(2, d, ld, 0, 0), "M");
    expect("{long,long,long}", st(3, l, l, l, 0), "M");
    expect("{long,long}", st(2, l, l, 0, 0), "II");
    expect("{char}", st(1, c, 0, 0, 0), "I");

    /* X87 return (%st0) versus sret, and stack argument alignment */
    {
        Type *ld1 = type_array(ld, 1);

        expect_ret("{ld}", st(1, ld, 0, 0, 0), ABI_RET_X87);
        expect_ret("{{ld}}", st(1, st(1, ld, 0, 0, 0), 0, 0, 0), ABI_RET_X87);
        expect_ret("{ld[1]}", st(1, ld1, 0, 0, 0), ABI_RET_X87);
        expect_ret("union{ld,ld}", un(ld, ld), ABI_RET_X87);
        expect_ret("{ld,ld}", st(2, ld, ld, 0, 0), ABI_RET_SRET);
        expect_ret("{ld,int}", st(2, ld, i, 0, 0), ABI_RET_SRET);
        expect_ret("{int,ld}", st(2, i, ld, 0, 0), ABI_RET_SRET);
        expect_ret("union{ld,double}", un(ld, d), ABI_RET_SRET);
        expect_ret("union{ld,int}", un(ld, i), ABI_RET_SRET);
        expect_ret("{long,long,long}", st(3, l, l, l, 0), ABI_RET_SRET);
        expect_ret("{double}", st(1, d, 0, 0, 0), ABI_RET_GPR);
        expect_align("long double", ld, 16);
        expect_align("{ld,int}", st(2, ld, i, 0, 0), 16);
        expect_align("{long,long,long}", st(3, l, l, l, 0), 8);
        expect_align("int", i, 8);
    }

    /* byte counts and register counts */
    abi_classify_record(st(3, f, f, f, 0), &p);
    checks++;
    if (p.bytes[0] != 8 || p.bytes[1] != 4 || p.nsse != 2 || p.ngpr != 0) {
        printf("FAIL {float x3} bytes/regs\n");
        failures++;
    }

    /* all-or-nothing register fit */
    abi_classify_record(st(2, d, d, 0, 0), &p);
    checks += 3;
    if (!abi_record_fits(&p, 6, 6)) { printf("FAIL fit 2sse\n"); failures++; }
    if (abi_record_fits(&p, 0, 7)) { printf("FAIL fit 7 xmm used\n"); failures++; }
    abi_classify_record(st(2, l, l, 0, 0), &p);
    if (abi_record_fits(&p, 5, 0)) { printf("FAIL fit 5 gpr used\n"); failures++; }
    abi_classify_record(st(2, l, d, 0, 0), &p);
    checks += 2;
    if (abi_record_fits(&p, 6, 0)) { printf("FAIL mixed gpr full\n"); failures++; }
    if (abi_record_fits(&p, 0, 8)) { printf("FAIL mixed xmm full\n"); failures++; }

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
