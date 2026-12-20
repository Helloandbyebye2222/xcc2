/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "ivset.h"

#define NR 400

typedef struct { int start, end, owner, live; } Ref;

static unsigned rng_state = 12345u;

static unsigned rnd(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return (rng_state >> 8) & 0xffffff;
}

static int ref_overlaps(const Ref *r, int n, int start, int end, int ignore)
{
    for (int i = 0; i < n; i++) {
        if (r[i].live && r[i].owner != ignore && r[i].end >= start &&
            r[i].start <= end)
            return 1;
    }
    return 0;
}

/* Random inserts, removes and queries checked against a brute-force list.
 * Small coordinate and owner ranges force duplicate starts and overlaps. */
void test_ivset_random(void)
{
    static Ref ref[NR];
    IvSet set;
    int n = 0;

    ivset_init(&set);
    for (int step = 0; step < 20000; step++) {
        unsigned op = rnd() % 10;

        if (op < 4 && n < NR) {
            int s = (int)(rnd() % 200);
            int e = s + (int)(rnd() % 30);
            int o = (int)(rnd() % 12);
            int dup = 0;

            for (int i = 0; i < n; i++)
                dup |= ref[i].live && ref[i].start == s &&
                       ref[i].end == e && ref[i].owner == o;
            if (dup)
                continue;
            ref[n++] = (Ref){s, e, o, 1};
            ivset_insert(&set, s, e, o);
        } else if (op < 6 && n > 0) {
            int i = (int)(rnd() % (unsigned)n);

            if (ref[i].live) {
                CHECK_EQ(ivset_remove(&set, ref[i].start, ref[i].end,
                                      ref[i].owner), 1);
                ref[i].live = 0;
            } else {
                CHECK_EQ(ivset_remove(&set, ref[i].start, ref[i].end,
                                      ref[i].owner), 0);
            }
        } else {
            int s = (int)(rnd() % 220);
            int e = s + (int)(rnd() % 10);
            int ig = (int)(rnd() % 14) - 1;

            CHECK_EQ(ivset_overlaps(&set, s, e, ig),
                     ref_overlaps(ref, n, s, e, ig));
        }
    }
}

void test_ivset_closed_ends(void)
{
    IvSet set;

    ivset_init(&set);
    CHECK_EQ(ivset_overlaps(&set, 0, 100, -1), 0);
    ivset_insert(&set, 10, 20, 1);
    CHECK_EQ(ivset_overlaps(&set, 20, 30, -1), 1);   /* touching counts */
    CHECK_EQ(ivset_overlaps(&set, 21, 30, -1), 0);
    CHECK_EQ(ivset_overlaps(&set, 0, 10, -1), 1);
    CHECK_EQ(ivset_overlaps(&set, 0, 9, -1), 0);
    CHECK_EQ(ivset_overlaps(&set, 10, 20, 1), 0);    /* owner ignored */
    ivset_insert(&set, 10, 20, 2);
    CHECK_EQ(ivset_overlaps(&set, 10, 20, 1), 1);
    CHECK_EQ(ivset_remove(&set, 10, 20, 2), 1);
    CHECK_EQ(ivset_remove(&set, 10, 20, 2), 0);
}
