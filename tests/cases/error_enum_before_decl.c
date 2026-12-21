/* SPDX-License-Identifier: MIT */
/* expect-error: use of undeclared identifier 'Z' */
int f(void) { return Z; }
enum { Z = 3 };
int main(void) { return f() - 3; }
