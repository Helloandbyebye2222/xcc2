/* SPDX-License-Identifier: MIT */
/* expect-error: use of undeclared identifier 'A' */
int main(void) { { enum { A = 1 }; } return A; }
