/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* A local whose address is passed to a call inside a loop must not be
 * constant-propagated: the callee changes it. */
static void bump(long *p) { (*p)++; }

static long counted(int n)
{
    long t = 0;
    int i;

    for (i = 0; i < n; i++)
        bump(&t);
    return t;
}

static long counted_while(int n)
{
    long t = 0;

    while (n-- > 0)
        bump(&t);
    return t;
}

int main(void)
{
    if (counted(3) != 3)
        return 1;
    if (counted_while(4) != 4)
        return 2;
    return 0;
}
