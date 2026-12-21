/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* A bare `struct S;` in a block declares a new tag (C89 3.5.2.3). */
struct S { int a; };
int main(void)
{
    {
        struct S;
        struct T { struct S *p; } t;
        struct S { int b; int c; } s;
        s.c = 0;
        t.p = &s;
        if (t.p->c) return 1;
    }
    { union S; union S { int u; } v; v.u = 0; if (v.u) return 2; }
    { struct S o; o.a = 0; return o.a; }
}
