/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* abi-role: caller */
/* abi-peer: many_args_callee_gcc.c */
/* Calls with more argument operands than registers (stack-passed tail). */
int many_i(int a, int b, int c, int d, int e, int g, int h, int i, int j,
           int k, int l, int m, int n, int o, int p, int q, int r, int s);
int many_m(long a, double b, long c, double d, long e, double f, long g,
           double h, long i, double j, long k, double l, long m, double n,
           long o, double p, long q, double r, long s, double t);
int main(void)
{
    int bad = 0;

    bad += many_i(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18);
    bad += many_m(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
                  19, 20);
    return bad != 0;
}
