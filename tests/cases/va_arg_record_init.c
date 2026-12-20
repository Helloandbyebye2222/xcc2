/* expect: 0 */
/* A local record initialized directly from va_arg (integer-only records:
 * register, split register and MEMORY classes). */
typedef struct __va_list_tag {
    unsigned int gp_offset;
    unsigned int fp_offset;
    void *overflow_arg_area;
    void *reg_save_area;
} va_list[1];
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)

struct I1 { long a; };
struct I2 { int a, b; };
struct I3 { long a, b; };
struct Big { long a, b, c; };

static int take(int n, ...)
{
    va_list ap;
    int bad = 0;

    va_start(ap, n);
    {
        struct I1 x = va_arg(ap, struct I1);
        struct I2 y = va_arg(ap, struct I2);
        struct I3 z = va_arg(ap, struct I3);
        struct Big w = va_arg(ap, struct Big);
        struct I1 v = va_arg(ap, struct I1);

        bad += x.a != 1;
        bad += y.a != 2 || y.b != 3;
        bad += z.a != 4 || z.b != 5;
        bad += w.a != 6 || w.b != 7 || w.c != 8;
        bad += v.a != 9;
    }
    va_end(ap);
    return bad + (n != 0);
}

int main(void)
{
    struct I1 a = { 1 }, e = { 9 };
    struct I2 b = { 2, 3 };
    struct I3 c = { 4, 5 };
    struct Big d = { 6, 7, 8 };

    return take(0, a, b, c, d, e) != 0;
}
