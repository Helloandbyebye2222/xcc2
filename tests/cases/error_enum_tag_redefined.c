/* SPDX-License-Identifier: MIT */
/* expect-error: redefinition of enum 'E' */
enum E { A };
enum E { B };
int main(void) { return 0; }
