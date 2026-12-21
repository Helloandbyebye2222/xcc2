/* SPDX-License-Identifier: MIT */
/* expect-error: redefinition of 'a' */
int a = 1, a = 2;
int main(void) { return 0; }
