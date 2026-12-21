/* SPDX-License-Identifier: MIT */
/* expect-error: redeclared 'T' as different kind of symbol */
typedef int T;
int T;
int main(void) { return 0; }
