/* SPDX-License-Identifier: MIT */
/* expect-error: use of 'E' with tag type that does not match previous declaration */
struct E { int a; };
enum E { A };
int main(void) { return 0; }
