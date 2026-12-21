/* SPDX-License-Identifier: MIT */
/* expect-error: array size is not an integer constant expression */
enum { N = 1 };
int main(void) { int N = 4; { int a[N]; return sizeof a; } }
