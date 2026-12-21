/* SPDX-License-Identifier: MIT */
/* expect: 0 */
int f(struct S { int a; } s) { struct S t; t = s; return t.a; }
int g(enum E { Q = 1 } e) { enum E v = Q; return v - e; }
int main(void) { return g(1); }
