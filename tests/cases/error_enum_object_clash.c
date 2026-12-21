/* SPDX-License-Identifier: MIT */
/* expect-error: redefinition of 'A' */
enum { A };
int A;
int main(void) { return 0; }
