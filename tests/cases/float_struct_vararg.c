/* expect: 0 */
/* float/double and mixed records through '...' and va_arg (psABI 3.5.7),
 * single translation unit; interop pairs live in tests/abi/float_vararg_*. */
typedef struct __va_list_tag {
    unsigned int gp_offset;
    unsigned int fp_offset;
    void *overflow_arg_area;
    void *reg_save_area;
} va_list[1];
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)

struct F2 { float x, y; };
struct F3 { float x, y, z; };
struct D2 { double a, b; };
struct DI { double d; long l; };
struct ID { int i; double d; };
struct FI { float f; int i; };
struct FA5 { float v[5]; };

/* Walks: int, F2, double, DI, F3, D2, ID, FI, FA5, long -- every record
 * class (SSE, mixed, MEMORY), with both pools exhausted part-way. */
static int walk(int first, ...)
{
    va_list ap;
    struct F2 f2; struct F3 f3; struct D2 d2; struct DI di; struct ID id;
    struct FI fi; struct FA5 fa; double d; long l; int bad = 0, i;

    va_start(ap, first);
    i = va_arg(ap, int);
    f2 = va_arg(ap, struct F2);
    d = va_arg(ap, double);
    di = va_arg(ap, struct DI);
    f3 = va_arg(ap, struct F3);
    d2 = va_arg(ap, struct D2);
    id = va_arg(ap, struct ID);
    fi = va_arg(ap, struct FI);
    fa = va_arg(ap, struct FA5);
    l = va_arg(ap, long);
    va_end(ap);
    bad += first != 1 || i != 2;
    bad += f2.x != 1.5f || f2.y != 2.5f;
    bad += d != 3.5;
    bad += di.d != 4.5 || di.l != 40;
    bad += f3.x != 5.5f || f3.y != 6.5f || f3.z != 7.5f;
    bad += d2.a != 8.5 || d2.b != 9.5;
    bad += id.i != 10 || id.d != 10.5;
    bad += fi.f != 11.5f || fi.i != 110;
    bad += fa.v[0] != 1 || fa.v[4] != 5;
    bad += l != 12345;
    return bad;
}

static int one(int n, ...)
{
    va_list ap;
    struct D2 a, b;

    va_start(ap, n);
    a = va_arg(ap, struct D2);
    b = va_arg(ap, struct D2);
    va_end(ap);
    return (a.a != 1 || a.b != 2 || b.a != 3 || b.b != 4) + (n != 7);
}

/* Two va_arg records in one expression must not share storage. */
static int sum2(struct D2 a, struct D2 b) { return (int)(a.a + a.b + b.a + b.b); }
static int pair(int n, ...)
{
    va_list ap;
    int r;

    va_start(ap, n);
    r = sum2(va_arg(ap, struct D2), va_arg(ap, struct D2));
    va_end(ap);
    return r != 2 * n;
}

int main(void)
{
    struct F2 f2 = { 1.5f, 2.5f };
    struct F3 f3 = { 5.5f, 6.5f, 7.5f };
    struct D2 d2 = { 8.5, 9.5 };
    struct DI di = { 4.5, 40 };
    struct ID id = { 10, 10.5 };
    struct FI fi = { 11.5f, 110 };
    struct FA5 fa = { { 1, 2, 3, 4, 5 } };
    struct D2 p = { 1, 2 }, q = { 3, 4 }, e = { 1, 1 };
    int bad = 0;

    bad += walk(1, 2, f2, 3.5, di, f3, d2, id, fi, fa, 12345L);
    bad += one(7, p, q);
    bad += pair(2, e, e);
    return bad != 0;
}
