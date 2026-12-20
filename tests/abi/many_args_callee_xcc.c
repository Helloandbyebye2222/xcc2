/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* abi-role: callee */
/* abi-peer: many_args_caller_gcc.c */
/* Calls with more argument operands than registers (stack-passed tail). */
int many_i(int a, int b, int c, int d, int e, int g, int h, int i, int j,
           int k, int l, int m, int n, int o, int p, int q, int r, int s)
{
    return (a != 1) + (b != 2) + (c != 3) + (d != 4) + (e != 5) + (g != 6) +
           (h != 7) + (i != 8) + (j != 9) + (k != 10) + (l != 11) + (m != 12) +
           (n != 13) + (o != 14) + (p != 15) + (q != 16) + (r != 17) + (s != 18);
}
int many_m(long a, double b, long c, double d, long e, double f, long g,
           double h, long i, double j, long k, double l, long m, double n,
           long o, double p, long q, double r, long s, double t)
{
    return (a != 1) + (b != 2) + (c != 3) + (d != 4) + (e != 5) + (f != 6) +
           (g != 7) + (h != 8) + (i != 9) + (j != 10) + (k != 11) + (l != 12) +
           (m != 13) + (n != 14) + (o != 15) + (p != 16) + (q != 17) + (r != 18) +
           (s != 19) + (t != 20);
}
