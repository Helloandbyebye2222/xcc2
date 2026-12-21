/* SPDX-License-Identifier: MIT */
/* expect-error: variable 'x' has incomplete type 'struct S' */
struct S { int a; };
int main(void)
{
    struct S;
    struct S x;
    return 0;
}
