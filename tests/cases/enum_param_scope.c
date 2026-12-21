/* SPDX-License-Identifier: MIT */
/* expect: 0 */
int p(enum { K = 1 } e);
int f(enum { K = 7, L = K + 1 } e) { struct { int b : L; } s; s.b = 0; return K + L + s.b; }
int q(enum { M = 1 } e);
enum { M = 2 };
int main(void) { return f(0) - 15 + M - 2; }
