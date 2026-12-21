/* SPDX-License-Identifier: MIT */
/* expect: 0 */
typedef int T;
enum { x = 5, N = 1 };
int main(void)
{
    { enum { T = 3, U = T + 1 }; if (T != 3 || U != 4) return 1; }
    { T y = 0; if (y) return 2; }
    { int x = 1; if (x != 1) return 3; }
    { enum { N = 7 }; int a[N]; if (sizeof a != 7 * sizeof(int)) return 4; }
    switch (x) { case x: break; default: return 5; }
    return N - 1;
}
