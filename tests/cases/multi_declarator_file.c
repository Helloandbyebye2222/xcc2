/* SPDX-License-Identifier: MIT */
/* expect: 0 */
int a, b = 2, *p, arr[3];
static int s1 = 1, s2 = 2;
extern int e1, e2;
int e1 = 4, e2;
typedef int A, *B;
typedef int T, U[sizeof(T)];
int f(void), g(void), x;
struct { int v; } m, n = {5};
int c[] = {1}, d[] = {1, 2};
int y = 1, z = sizeof y;
A q = 3; B qp = &q;
int f(void) { return 1; }
int g(void) { return 2; }
int main(void)
{
    U u;
    p = &b; arr[2] = 1; m = n;
    if (a || *p != 2 || arr[2] != 1 || s1 + s2 != 3 || e1 != 4 || e2) return 1;
    if (f() + g() + x != 3 || m.v != 5) return 2;
    if (sizeof c != sizeof(int) || sizeof d != 2 * sizeof(int)) return 3;
    if (z != sizeof(int) || *qp != 3 || sizeof u != 4 * sizeof(int)) return 5;
    return 0;
}
