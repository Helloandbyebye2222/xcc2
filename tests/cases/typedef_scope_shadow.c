/* expect: 7 */
/* A typedef name can be shadowed by an inner typedef or by an ordinary
 * identifier (C89 3.1.2.1, 3.1.2.3); leaving the scope restores the outer
 * meaning. */
typedef int T;

int main(void)
{
    T a = 1;
    {
        typedef char T;
        T b = 2;
        {
            int T = 3;
            b = b + T;
        }
        a = a + b;
        if (sizeof(T) != 1)
            return 90;
    }
    if (sizeof(T) != sizeof(int))
        return 91;
    {
        T c = 1;
        a = a + c;
    }
    return a;
}
