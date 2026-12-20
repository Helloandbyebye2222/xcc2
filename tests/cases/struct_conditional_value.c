/* expect: 0 */
/* A conditional expression of struct or union type used as an object:
 * member access, argument, return value, assignment and initializer, with
 * variable and call arms (including an sret-sized record). */
struct P { long a, b; };
struct Q { long a, b, c; };
union W { long l; char c; };

struct P mkp(long v) { struct P p; p.a = v; p.b = v + 1; return p; }
struct Q mkq(long v) { struct Q q; q.a = v; q.b = v + 1; q.c = v + 2; return q; }
long sum(struct P p) { return p.a + p.b; }
long sumq(struct Q q) { return q.a + q.b + q.c; }
struct P pick(int c) { return c ? mkp(10) : mkp(20); }
struct Q pickq(int c, struct Q x, struct Q y) { return c ? x : y; }

int main(int argc, char **argv)
{
    struct P x, y, z;
    struct Q qx, qy, qz;
    union W u, v;
    int one = argc;     /* 1 */
    int zero = argc - 1;
    int bad = 0;

    x.a = 1; x.b = 2;
    y.a = 3; y.b = 4;
    qx = mkq(1);
    qy = mkq(100);

    bad += (one ? x : y).a != 1;
    bad += (zero ? x : y).b != 4;
    bad += (one ? mkp(5) : mkp(6)).a != 5;
    bad += (zero ? mkp(5) : mkp(6)).b != 7;
    bad += sum(one ? x : y) != 3;
    bad += sum(zero ? mkp(1) : y) != 7;
    bad += sumq(one ? qx : qy) != 6;
    bad += sumq(zero ? mkq(7) : mkq(8)) != 27;
    bad += pick(1).a != 10;
    bad += pick(0).a != 20;
    bad += pickq(1, qx, qy).c != 3;
    bad += pickq(0, qx, qy).c != 102;
    z = one ? x : mkp(9);
    bad += z.a != 1 || z.b != 2;
    z = zero ? x : mkp(9);
    bad += z.a != 9 || z.b != 10;
    qz = zero ? qx : mkq(30);
    bad += qz.c != 32;
    {
        struct P init = one ? mkp(40) : y;
        bad += init.a != 40;
    }
    bad += (one ? (zero ? x : y) : x).a != 3;
    {
        struct P copy = y;
        struct Q qcopy = one ? qx : qy;
        bad += copy.a != 3 || copy.b != 4 || qcopy.c != 3;
    }
    u.l = 5; v.l = 6;
    bad += (one ? u : v).l != 5;
    bad += (zero ? u : v).l != 6;
    return bad != 0;
}
