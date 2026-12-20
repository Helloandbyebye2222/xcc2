/* expect: 0 */
/* Float/double records by value in the supported expression forms: member of
 * a call, assignment, nested call, function pointer, copy, array, and
 * recursion.  Struct-valued ?: is covered by struct_conditional_value.c. */
struct P { float x, y; };
struct M { double d; long l; };
struct Q { double a, b; };

struct P mkp(float x, float y) { struct P p; p.x = x; p.y = y; return p; }
struct M mkm(double d, long l) { struct M m; m.d = d; m.l = l; return m; }
struct Q mkq(double a, double b) { struct Q q; q.a = a; q.b = b; return q; }
float sump(struct P p) { return p.x + p.y; }
struct P swapp(struct P p) { return mkp(p.y, p.x); }
struct Q addq(struct Q a, struct Q b) { return mkq(a.a + b.a, a.b + b.b); }

/* recursion: sum 1..n as a struct accumulator */
struct Q rec(int n)
{
    if (n == 0)
        return mkq(0, 0);
    return addq(mkq(n, 1), rec(n - 1));
}

int main(void)
{
    struct P (*fp)(float, float) = mkp;
    struct P arr[3];
    struct P a, b, c;
    struct M m;
    struct Q q;
    int bad = 0;

    bad += mkp(1.5f, 2.5f).y != 2.5f;             /* f().x */
    a = mkp(3, 4);                                /* a = f() */
    bad += a.x != 3 || a.y != 4;
    bad += sump(mkp(5, 6)) != 11;                 /* g(f()) */
    bad += sump(swapp(mkp(7, 8))) != 15;
    b = fp(9, 10);                                /* via function pointer */
    bad += b.x != 9 || b.y != 10;
    c = b;                                        /* copy between locals */
    bad += c.x != 9 || c.y != 10;
    arr[0] = mkp(1, 1); arr[1] = mkp(2, 2); arr[2] = swapp(mkp(3, 4));
    bad += sump(arr[2]) != 7 || arr[2].x != 4;    /* array element */
    m = mkm(2.5, 7);
    bad += m.d != 2.5 || m.l != 7;                /* INTEGER + SSE parts */
    bad += mkm(1.0, 42).l != 42;
    q = rec(4);                                   /* recursion */
    bad += q.a != 10 || q.b != 4;
    return bad;
}
