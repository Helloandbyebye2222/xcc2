/* SPDX-License-Identifier: MIT */
/* expect: 0 */
int f(void) { enum { A = 1 }; return A; }
int g(void) { enum { A = 2 }; return A; }
int main(void) { return f() + g() - 3; }
