/* expect: 9 */
/* A struct tag declared in an inner block hides the outer tag with the same
 * name until the block ends (C89 3.1.2.1, 3.5.2.3). */
struct S { int a; };

int main(void)
{
    struct S x;
    x.a = 1;
    {
        struct S { char c; char d; };
        struct S y;
        y.c = 3;
        y.d = 4;
        x.a = x.a + y.c + y.d;
        if (sizeof(struct S) != 2)
            return 90;
    }
    if (sizeof(struct S) != sizeof(int))
        return 91;
    return x.a + 1;
}
