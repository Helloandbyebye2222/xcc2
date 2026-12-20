/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* Assigning a constant after the address was taken must not bind the local:
 * a later store through the alias, or a call using it, changes the value. */
static void bump(long *p) { (*p)++; }

static long via_pointer_arg(void)
{
    long t;
    long *p = &t;

    t = 0;
    bump(p);
    return t;
}

static int via_deref_loop(int n)
{
    int x = 5;
    int *q = &x;

    while (n-- > 0)
        *q += 2;
    return x;
}

static long through_checklist(int n)
{
    long total = 0;
    int i;

    for (i = 0; i < n; i++)
        bump(&total);
    return total;
}

int main(void)
{
    if (via_pointer_arg() != 1)
        return 1;
    if (via_deref_loop(2) != 9)
        return 2;
    if (through_checklist(5) != 5)
        return 3;
    return 0;
}
