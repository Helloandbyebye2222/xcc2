/* expect: 0 */
/* Records with long double members by value (class X87, psABI 3.2.3): a
 * record that is exactly one long double returns in %st0, every other one
 * through sret, and all of them are passed in memory with 16-byte alignment.
 * Covers the expression forms (member of a call, assignment, nested call,
 * return f(), function pointer, copy, array, recursion) and checks that
 * calls whose %st0 result is discarded leave the x87 stack balanced. */
struct L { long double x; };
struct LL { long double a, b; };
struct LI { long double a; int i; };
union U { long double a; long double b; };
struct L g;
struct L *pp;

struct L mkl(long double x) { struct L l; l.x = x; return l; }
struct LL mkll(long double a, long double b)
{
    struct LL v; v.a = a; v.b = b; return v;
}
struct LI mkli(long double a, int i) { struct LI v; v.a = a; v.i = i; return v; }
union U mku(long double x) { union U u; u.a = x; return u; }

struct L fwd(long double x) { return mkl(x); }                 /* return f(); */
long double getx(struct L l) { return l.x; }
long double sumll(struct LL v) { return v.a + v.b; }
/* odd GPR count before and after: alignment of the stack argument */
long double mixed(int a, struct L l, int b, struct LL v, char c)
{
    return a + l.x + b + v.a + v.b + c;
}
/* six GPR arguments used up, then a memory-class record and another one */
long double f6(long a, long b, long c, long d, long e, long f, struct L l,
               int z, struct LL v)
{
    return a + b + c + d + e + f + l.x + z + v.a + v.b;
}
struct L addl(struct L a, struct L b) { return mkl(a.x + b.x); }

struct L rec(int n)
{
    if (n == 0)
        return mkl(0);
    return addl(mkl(n), rec(n - 1));
}

int main(void)
{
    struct L (*fp)(long double) = mkl;
    struct L a, b, c, arr[3];
    struct LL ll;
    struct LI li;
    union U u;
    int bad = 0;
    int i;
    int cond = 1;

    for (i = 0; i < 20; i++)        /* discarded %st0 results */
        mkl(i);
    bad += mkl(1.5L).x != 1.5L;                      /* f().x */
    a = mkl(3.25L);                                  /* a = f() */
    bad += a.x != 3.25L;
    bad += getx(mkl(5)) != 5;                        /* g(f()) */
    bad += getx(fwd(7)) != 7;                        /* return f(); */
    b = fp(9);                                       /* function pointer */
    bad += b.x != 9;
    c = b;                                           /* copy */
    bad += c.x != 9;
    arr[0] = mkl(1); arr[1] = mkl(2); arr[2] = fwd(3);
    bad += arr[0].x + arr[1].x + arr[2].x != 6;      /* array element */
    ll = mkll(1.25L, 2.5L);                          /* sret */
    bad += ll.a != 1.25L || ll.b != 2.5L;
    bad += sumll(mkll(4, 5)) != 9;
    li = mkli(8.5L, 3);
    bad += li.a != 8.5L || li.i != 3;
    u = mku(6.75L);                                  /* union of long doubles */
    bad += u.b != 6.75L;
    bad += mixed(1, mkl(2), 3, mkll(4, 5), 6) != 21;
    bad += rec(5).x != 15;                           /* recursion */
    g = mkl(4.5L);                                   /* global destination */
    bad += g.x != 4.5L;
    pp = &arr[1];
    *pp = mkl(2.5L);                                 /* through a pointer */
    bad += arr[1].x != 2.5L;
    c = cond ? mkl(1) : mkl(2);                      /* ?: with call arms */
    bad += c.x != 1;
    c = !cond ? mkl(1) : mkl(2);
    bad += c.x != 2;
    bad += (cond ? mkl(7) : mkl(8)).x != 7;
    bad += f6(1, 2, 3, 4, 5, 6, mkl(7), 8, mkll(9, 10)) != 55;
    bad += mkll(1, 2).b != 2;
    return bad;
}
