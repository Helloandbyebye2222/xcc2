/* SPDX-License-Identifier: MIT */

/* regalloc.c - Register allocation.
 *
 * A range-aware weighted linear scan assigns physical registers or spill
 * slots from the live ranges liveness.c computes. */
#include "regalloc.h"
#include "lir.h"
#include "lir_cfg.h"
#include "arena.h"
#include "diag.h"
#include "ivset.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int vreg;
    int end;
} Active;

/* Spill slots of one (size, align) class. A min segment tree over each
 * slot's last_end finds the lowest-index slot free at a given start in
 * O(log n), so reuse picks exactly what a first-fit scan would. */
typedef struct {
    int size;
    int align;
    int n;
    int cap;            /* leaf count, a power of two */
    int *tree;          /* 2 * cap entries; INT_MAX marks unused leaves */
    int *off;           /* frame offset per slot */
} SlotClass;

typedef struct {
    SlotClass *classes;
    int nclasses;
    int cap;
    int nspill;
    int spill_bytes;
} SpillState;

static long align_up(long value, int align)
{
    return (value + align - 1) & -(long)align;
}

static int new_spill_offset(const Function *fn, int *spill_bytes,
                            int size, int align)
{
    long end = align_up((long)fn->locals_size + *spill_bytes + size,
                        align);

    if (end > INT_MAX)
        diag_fatal("stack frame is too large");
    *spill_bytes = (int)end - fn->locals_size;
    return -(int)end;
}

static SlotClass *slot_class(SpillState *ss, int size, int align)
{
    for (int i = 0; i < ss->nclasses; i++) {
        if (ss->classes[i].size == size && ss->classes[i].align == align)
            return &ss->classes[i];
    }
    if (ss->nclasses == ss->cap) {
        int new_cap = ss->cap ? ss->cap * 2 : 4;
        SlotClass *n = arena_alloc((size_t)new_cap * sizeof(*n));

        if (ss->nclasses)
            memcpy(n, ss->classes, (size_t)ss->nclasses * sizeof(*n));
        ss->classes = n;
        ss->cap = new_cap;
    }
    SlotClass *c = &ss->classes[ss->nclasses++];
    memset(c, 0, sizeof(*c));
    c->size = size;
    c->align = align;
    return c;
}

static void slot_set(SlotClass *c, int slot, int last_end)
{
    int i = c->cap + slot;

    c->tree[i] = last_end;
    for (i >>= 1; i >= 1; i >>= 1) {
        int l = c->tree[2 * i];
        int r = c->tree[2 * i + 1];
        c->tree[i] = l < r ? l : r;
    }
}

static void slot_grow(SlotClass *c)
{
    int new_cap = c->cap ? c->cap * 2 : 16;
    int *tree = arena_alloc((size_t)2 * new_cap * sizeof(*tree));
    int *off = arena_alloc((size_t)new_cap * sizeof(*off));

    for (int i = 0; i < 2 * new_cap; i++)
        tree[i] = INT_MAX;
    for (int i = 0; i < c->n; i++) {
        off[i] = c->off[i];
        tree[new_cap + i] = c->tree[c->cap + i];
    }
    for (int i = new_cap - 1; i >= 1; i--) {
        int l = tree[2 * i];
        int r = tree[2 * i + 1];
        tree[i] = l < r ? l : r;
    }
    c->tree = tree;
    c->off = off;
    c->cap = new_cap;
}

static int assign_spill_slot(SpillState *ss, Function *fn, LirType type,
                             int start, int end)
{
    int size = lir_type_storage_size(type);
    int align = lir_type_storage_align(type);
    SlotClass *c = slot_class(ss, size, align);

    if (c->n > 0 && c->tree[1] < start) {
        int i = 1;

        while (i < c->cap)
            i = c->tree[2 * i] < start ? 2 * i : 2 * i + 1;
        slot_set(c, i - c->cap, end);
        return c->off[i - c->cap];
    }

    ss->nspill++;
    int off = new_spill_offset(fn, &ss->spill_bytes, size, align);

    if (c->n == c->cap)
        slot_grow(c);
    c->off[c->n] = off;
    slot_set(c, c->n, end);
    c->n++;
    return off;
}

static int intervals_overlap(const LiveInterval *a, const LiveInterval *b)
{
    int i = 0;
    int j = 0;

    while (i < a->nranges && j < b->nranges) {
        const LiveRange *ra = &a->ranges[i];
        const LiveRange *rb = &b->ranges[j];

        if (ra->end < rb->start)
            i++;
        else if (rb->end < ra->start)
            j++;
        else
            return 1;
    }
    return 0;
}

/* Sorted copies of what intervals are tested against, so each test is a
 * binary search per live range instead of a scan of the whole function. */
typedef struct {
    int ncalls;
    int *calls;                     /* call clobber positions, ascending */
    int npts[PHYS_COUNT];
    int *pts[PHYS_COUNT];           /* fixed-register points, ascending */
} RegIndex;

static int int_cmp(const void *a, const void *b)
{
    int x = *(const int *)a;
    int y = *(const int *)b;

    return (x > y) - (x < y);
}

static void reg_index_build(RegIndex *ri, const LirFn *lf, const Liveness *lv)
{
    int ncalls = 0;

    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        for (int i = 0; i < block->ninstr; i++)
            ncalls += block->instrs[i].op == LIR_CALL;
    }
    ri->calls = arena_alloc(((size_t)ncalls + 1) * sizeof(*ri->calls));
    ri->ncalls = 0;
    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        for (int i = 0; i < block->ninstr; i++) {
            if (block->instrs[i].op == LIR_CALL)
                ri->calls[ri->ncalls++] = block->instrs[i].position + 1;
        }
    }
    qsort(ri->calls, (size_t)ri->ncalls, sizeof(int), int_cmp);

    for (int p = 0; p < PHYS_COUNT; p++) {
        const PhysBlocks *pb = &lv->phys[p];

        ri->npts[p] = pb->npts;
        ri->pts[p] = arena_alloc(((size_t)pb->npts + 1) * sizeof(int));
        if (pb->npts)
            memcpy(ri->pts[p], pb->pts, (size_t)pb->npts * sizeof(int));
        qsort(ri->pts[p], (size_t)pb->npts, sizeof(int), int_cmp);
    }
}

/* 1 if some value in the ascending array lies in [lo, hi]. */
static int sorted_hits(const int *a, int n, int lo, int hi)
{
    int l = 0;
    int h = n;

    while (l < h) {
        int m = l + (h - l) / 2;

        if (a[m] < lo)
            l = m + 1;
        else
            h = m;
    }
    return l < n && a[l] <= hi;
}

static int reg_blocked(const RegIndex *ri, int phys, const LiveInterval *iv)
{
    for (int i = 0; i < iv->nranges; i++) {
        if (sorted_hits(ri->pts[phys], ri->npts[phys], iv->ranges[i].start,
                        iv->ranges[i].end))
            return 1;
    }
    return 0;
}

static int interval_spans_call(const RegIndex *ri, const LiveInterval *iv)
{
    for (int i = 0; i < iv->nranges; i++) {
        if (sorted_hits(ri->calls, ri->ncalls, iv->ranges[i].start,
                        iv->ranges[i].end))
            return 1;
    }
    return 0;
}

static int reg_ok_for_interval(const TargetDesc *td, int phys, int cross_call)
{
    if (phys < 0)
        return 0;
    if (!cross_call)
        return 1;
    return !(td->caller_saved_mask & (1u << phys));
}

/* Which vregs hold each physical register, as an interval set per
 * register. Every write to reg[] goes through assign_phys so the sets always
 * mirror it exactly. */
typedef struct {
    const RegIndex *ri;
    const Liveness *lv;
    IvSet set[PHYS_COUNT];
} PhysSets;

static void phys_sets_init(PhysSets *ps, const RegIndex *ri,
                           const Liveness *lv)
{
    ps->ri = ri;
    ps->lv = lv;
    for (int p = 0; p < PHYS_COUNT; p++)
        ivset_init(&ps->set[p]);
}

static void assign_phys(PhysSets *ps, int *reg, int v, int r)
{
    const LiveInterval *iv = &ps->lv->by_vreg[v];

    if (reg[v] >= 0) {
        for (int i = 0; i < iv->nranges; i++)
            ivset_remove(&ps->set[reg[v]], iv->ranges[i].start,
                         iv->ranges[i].end, v);
    }
    reg[v] = r;
    if (r >= 0) {
        for (int i = 0; i < iv->nranges; i++)
            ivset_insert(&ps->set[r], iv->ranges[i].start,
                         iv->ranges[i].end, v);
    }
}

static int phys_available(const PhysSets *ps, int current, int phys,
                          int ignore)
{
    const LiveInterval *iv = &ps->lv->by_vreg[current];

    if (reg_blocked(ps->ri, phys, iv))
        return 0;
    for (int i = 0; i < iv->nranges; i++) {
        if (ivset_overlaps(&ps->set[phys], iv->ranges[i].start,
                           iv->ranges[i].end, ignore))
            return 0;
    }
    return 1;
}

static int free_reg(const TargetDesc *td, const PhysSets *ps, int current,
                    int cross_call)
{
    RegClass reg_class = lir_vreg_class(ps->lv->fn, current);

    for (int i = 0; i < td->nalloc[reg_class]; i++) {
        int r = td->alloc_order[reg_class][i];
        if (!reg_ok_for_interval(td, r, cross_call))
            continue;
        if (!phys_available(ps, current, r, LIR_NO_VREG))
            continue;
        return r;
    }
    return REG_NONE;
}

static void active_remove(Active *active, int *nactive, int idx)
{
    for (int i = idx + 1; i < *nactive; i++)
        active[i - 1] = active[i];
    (*nactive)--;
}

static void active_insert(Active *active, int *nactive, int vreg, int end)
{
    int i = *nactive;
    while (i > 0 && active[i - 1].end > end) {
        active[i] = active[i - 1];
        i--;
    }
    active[i].vreg = vreg;
    active[i].end = end;
    (*nactive)++;
}

static int active_index(const Active *active, int nactive, int vreg)
{
    for (int i = 0; i < nactive; i++) {
        if (active[i].vreg == vreg)
            return i;
    }
    return -1;
}

static void expire(Active *active, int *nactive, const Liveness *lv, int start)
{
    for (int j = 0; j < *nactive; j++) {
        int v = active[j].vreg;
        if (lv->by_vreg[v].end >= start)
            return;
        active_remove(active, nactive, j);
        j--;
    }
}

static unsigned remaining_spill_weight(const LiveInterval *iv, int position)
{
    unsigned weight = 0;

    for (int i = 0; i < iv->npositions; i++) {
        if (iv->positions[i].position < position)
            continue;
        if (weight > (unsigned)INT_MAX - iv->positions[i].weight)
            return INT_MAX;
        weight += iv->positions[i].weight;
    }
    return weight;
}

static int pick_spill_victim(const Active *active, int nactive, const LirFn *lf,
                             const Liveness *lv, int current, int position)
{
    if (nactive == 0)
        return REG_NONE;

    int best = REG_NONE;
    unsigned best_weight = INT_MAX;
    int best_end = -1;
    int current_home = lir_is_home_vreg(lf, current);

    for (int pass = 0; pass < 2 && best == REG_NONE; pass++) {
        for (int j = 0; j < nactive; j++) {
            int v = active[j].vreg;
            unsigned weight;
            int end;

            if (lir_vreg_class(lf, v) != lir_vreg_class(lf, current))
                continue;
            if (lir_vreg_precolor(lf, v) >= 0)
                continue;
            if (!current_home && lir_is_home_vreg(lf, v))
                continue;
            if (pass == 0 && lir_is_home_vreg(lf, v))
                continue;
            weight = remaining_spill_weight(&lv->by_vreg[v], position);
            end = lv->by_vreg[v].end;
            if (best == REG_NONE || weight < best_weight ||
                (weight == best_weight && end > best_end)) {
                best_weight = weight;
                best_end = end;
                best = v;
            }
        }
    }
    return best;
}

static int align_frame_size(long raw)
{
    if (raw < 0 || raw > INT_MAX - 15)
        diag_fatal("stack frame is too large");
    return (int)((raw + 15) & ~15);
}

static int mask_count(unsigned mask)
{
    int count = 0;

    while (mask) {
        count += mask & 1u;
        mask >>= 1;
    }
    return count;
}

/* Return the input that the target can consume destructively in dst.  When
   that input dies here, assigning it and dst the same register avoids the
   otherwise mandatory copy imposed by x86's two-address instructions. */
static int coalesce_source(const Instr *ins)
{
    if (ins->a.kind != OPND_VREG || ins->dst == LIR_NO_VREG)
        return LIR_NO_VREG;

    switch (ins->op) {
    case LIR_MOV:
    case LIR_ADD:
    case LIR_SUB:
    case LIR_MUL:
    case LIR_AND:
    case LIR_XOR:
    case LIR_OR:
    case LIR_SHL:
    case LIR_SHR:
    case LIR_SAR:
    case LIR_NEG:
    case LIR_FADD:
    case LIR_FSUB:
    case LIR_FMUL:
    case LIR_FDIV:
    case LIR_FNEG:
        return ins->a.u.vreg;
    case LIR_CONV:
        if (ins->conv == CONV_ZEXT32 || ins->conv == CONV_SEXT32_64 ||
            ins->conv == CONV_TRUNC_LO32)
            return ins->a.u.vreg;
        return LIR_NO_VREG;
    default:
        return LIR_NO_VREG;
    }
}

static int is_register_affinity(const LirFn *lf, const Liveness *lv,
                                const Instr *ins, int *src_out)
{
    int src = coalesce_source(ins);

    if (src == LIR_NO_VREG ||
        lv->by_vreg[ins->dst].start != ins->position ||
        lv->by_vreg[src].end != ins->position ||
        lir_vreg_precolor(lf, ins->dst) >= 0 ||
        lir_vreg_precolor(lf, src) >= 0 ||
        lir_vreg_class(lf, ins->dst) != lir_vreg_class(lf, src))
        return 0;
    *src_out = src;
    return 1;
}

/* Improve two-address placement after linear scan, without perturbing the
   scan's spill decisions.  Restrict recoloring to values with one incoming
   affinity and no outgoing affinity, so satisfying this edge cannot break a
   different already-coalesced edge. */
static void improve_register_affinities(const LirFn *lf, const Liveness *lv,
                                        const TargetDesc *td,
                                        const RegIndex *ri, PhysSets *ps,
                                        int *reg)
{
    int nv = lf->nvreg;
    int *incoming = arena_alloc_zeroed((size_t)nv * sizeof(*incoming));
    int *outgoing = arena_alloc_zeroed((size_t)nv * sizeof(*outgoing));

    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        for (int i = 0; i < block->ninstr; i++) {
            const Instr *ins = &block->instrs[i];
            int src;

            if (!is_register_affinity(lf, lv, ins, &src))
                continue;
            incoming[ins->dst]++;
            outgoing[src]++;
        }
    }

    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        for (int i = 0; i < block->ninstr; i++) {
            const Instr *ins = &block->instrs[i];
            int src;

            if (!is_register_affinity(lf, lv, ins, &src) ||
                incoming[ins->dst] != 1 || outgoing[ins->dst] != 0 ||
                reg[src] < 0 || reg[ins->dst] < 0 ||
                reg[src] == reg[ins->dst])
                continue;
            int preferred = reg[src];
            int cross_call = interval_spans_call(ri, &lv->by_vreg[ins->dst]);
            if (reg_ok_for_interval(td, preferred, cross_call) &&
                phys_available(ps, ins->dst, preferred, src))
                assign_phys(ps, reg, ins->dst, preferred);
        }
    }
}

void regalloc_trivial(LirFn *lf, Function *fn, AllocResult *out)
{
    int max_out = lir_max_outgoing(lf);
    int spill_bytes = 0;

    out->vreg_reg = arena_alloc((size_t)lf->nvreg * sizeof(*out->vreg_reg));
    out->vreg_off = arena_alloc((size_t)lf->nvreg * sizeof(*out->vreg_off));
    for (int i = 0; i < lf->nvreg; i++) {
        out->vreg_reg[i] = REG_NONE;
        out->vreg_off[i] = new_spill_offset(fn, &spill_bytes,
            lir_type_storage_size(lir_vreg_type(lf, i)),
            lir_type_storage_align(lir_vreg_type(lf, i)));
    }

    out->used_callee_saved = 0;
    out->fragment_parent = NULL;
    out->live_vregs = lf->nvreg;
    out->register_vregs = 0;
    out->spilled_vregs = lf->nvreg;
    out->spill_slots = lf->nvreg;
    out->range_reuses = 0;
    out->split_vregs = 0;
    out->split_fragments = 0;
    out->split_moves = 0;
    out->outgoing_size = max_out;
    out->frame_size = align_frame_size(
        (long)fn->locals_size + spill_bytes + max_out);
}

/* Number of vregs that share a register with an earlier, disjoint vreg.
 * Walks only the vregs on the same register, in vreg order, and stops at the
 * first disjoint one, so the usual case costs one comparison. */
static int count_range_reuses(const Liveness *lv, const int *reg, int nv)
{
    int *head = arena_alloc((size_t)PHYS_COUNT * sizeof(*head));
    int *tail = arena_alloc((size_t)PHYS_COUNT * sizeof(*tail));
    int *next = arena_alloc((size_t)nv * sizeof(*next));
    int reuses = 0;

    for (int p = 0; p < PHYS_COUNT; p++)
        head[p] = tail[p] = -1;
    for (int v = 0; v < nv; v++) {
        int r = reg[v];

        next[v] = -1;
        if (r < 0)
            continue;
        for (int u = head[r]; u >= 0; u = next[u]) {
            if (!intervals_overlap(&lv->by_vreg[u], &lv->by_vreg[v])) {
                reuses++;
                break;
            }
        }
        if (head[r] < 0)
            head[r] = v;
        else
            next[tail[r]] = v;
        tail[r] = v;
    }
    return reuses;
}

static void regalloc_pass(LirFn *lf, Function *fn, const Liveness *lv,
                          const TargetDesc *td,
                          const unsigned char *force_stack, AllocResult *out)
{
    int max_out = lir_max_outgoing(lf);
    int nv = lf->nvreg;

    if (nv == 0) {
        out->vreg_reg = NULL;
        out->vreg_off = NULL;
        out->fragment_parent = NULL;
        out->used_callee_saved = 0;
        out->live_vregs = 0;
        out->register_vregs = 0;
        out->spilled_vregs = 0;
        out->spill_slots = 0;
        out->range_reuses = 0;
        out->split_vregs = 0;
        out->split_fragments = 0;
        out->split_moves = 0;
        out->outgoing_size = max_out;
        out->frame_size = align_frame_size((long)fn->locals_size + max_out);
        return;
    }

    int *reg = arena_alloc((size_t)nv * sizeof(*reg));
    int *stackloc = arena_alloc_zeroed((size_t)nv * sizeof(*stackloc));
    int *move_src = arena_alloc((size_t)nv * sizeof(*move_src));
    SpillState ss = {0};
    RegIndex ri;
    PhysSets ps;

    reg_index_build(&ri, lf, lv);
    phys_sets_init(&ps, &ri, lv);

    for (int i = 0; i < nv; i++) {
        reg[i] = REG_NONE;
        move_src[i] = LIR_NO_VREG;
    }
    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        for (int i = 0; i < block->ninstr; i++) {
            const Instr *ins = &block->instrs[i];
            if (ins->op == LIR_MOV && ins->dst != LIR_NO_VREG &&
                ins->a.kind == OPND_VREG &&
                lv->by_vreg[ins->dst].start == ins->position &&
                lv->by_vreg[ins->a.u.vreg].end == ins->position)
                move_src[ins->dst] = ins->a.u.vreg;
        }
    }

    Active *active = arena_alloc((size_t)nv * sizeof(*active));
    int nactive = 0;

    for (int si = 0; si < lv->nsorted; si++) {
        int v = lv->sorted[si].vreg;
        const LiveInterval *iv = &lv->by_vreg[v];
        int start = iv->start;
        int end = iv->end;
        int fixed = lir_vreg_precolor(lf, v);

        expire(active, &nactive, lv, start);

        if (force_stack && force_stack[v]) {
            stackloc[v] = assign_spill_slot(
                &ss, fn, lir_vreg_type(lf, v), start, end);
            continue;
        }

        if (lir_vreg_class(lf, v) == REG_CLASS_MEMORY) {
            stackloc[v] = assign_spill_slot(
                &ss, fn, lir_vreg_type(lf, v), start, end);
            continue;
        }

        if (fixed >= 0) {
            assign_phys(&ps, reg, v, fixed);
            active_insert(active, &nactive, v, end);
            continue;
        }

        int cross_call = interval_spans_call(&ri, iv);
        int r = REG_NONE;
        int src = move_src[v];
        if (src != LIR_NO_VREG && reg[src] >= 0 &&
            lir_vreg_class(lf, src) == lir_vreg_class(lf, v)) {
            int preferred = reg[src];
            if (reg_ok_for_interval(td, preferred, cross_call) &&
                phys_available(&ps, v, preferred, src)) {
                r = preferred;
            }
        }
        if (r == REG_NONE)
            r = free_reg(td, &ps, v, cross_call);
        if (r == REG_NONE) {
            int spill_v = pick_spill_victim(active, nactive, lf, lv, v, start);
            int steal = 0;

            if (spill_v != REG_NONE) {
                unsigned victim_weight = remaining_spill_weight(
                    &lv->by_vreg[spill_v], start);
                unsigned current_weight = remaining_spill_weight(iv, start);

                if ((victim_weight < current_weight ||
                     (victim_weight == current_weight &&
                      lv->by_vreg[spill_v].end > end)) &&
                    reg_ok_for_interval(td, reg[spill_v], cross_call) &&
                    phys_available(&ps, v, reg[spill_v], spill_v))
                    steal = 1;
            }

            if (steal) {
                int stolen = reg[spill_v];

                stackloc[spill_v] = assign_spill_slot(
                    &ss, fn, lir_vreg_type(lf, spill_v),
                    lv->by_vreg[spill_v].start,
                    lv->by_vreg[spill_v].end);
                assign_phys(&ps, reg, spill_v, REG_NONE);
                assign_phys(&ps, reg, v, stolen);
                {
                    int idx = active_index(active, nactive, spill_v);
                    if (idx >= 0)
                        active_remove(active, &nactive, idx);
                }
                active_insert(active, &nactive, v, end);
            } else {
                stackloc[v] = assign_spill_slot(
                    &ss, fn, lir_vreg_type(lf, v), start, end);
            }
            continue;
        }

        assign_phys(&ps, reg, v, r);
        active_insert(active, &nactive, v, end);
    }

    improve_register_affinities(lf, lv, td, &ri, &ps, reg);

    unsigned used_callee = 0;
    for (int i = 0; i < nv; i++) {
        int r = reg[i];
        if (r >= 0 && (td->callee_saved_mask & (1u << r)))
            used_callee |= 1u << r;
    }

    out->vreg_reg = arena_alloc((size_t)nv * sizeof(*out->vreg_reg));
    out->vreg_off = arena_alloc((size_t)nv * sizeof(*out->vreg_off));
    for (int i = 0; i < nv; i++) {
        out->vreg_reg[i] = reg[i];
        out->vreg_off[i] = stackloc[i];
    }

    out->used_callee_saved = used_callee;
    out->fragment_parent = NULL;
    out->live_vregs = lv->nsorted;
    out->register_vregs = 0;
    for (int i = 0; i < nv; i++) {
        if (lv->by_vreg[i].end >= 0 && reg[i] >= 0)
            out->register_vregs++;
    }
    out->spilled_vregs = out->live_vregs - out->register_vregs;
    out->spill_slots = ss.nspill;
    out->range_reuses = count_range_reuses(lv, reg, nv);
    out->outgoing_size = max_out;
    out->split_vregs = 0;
    out->split_fragments = 0;
    out->split_moves = 0;
    out->frame_size = align_frame_size(
        (long)fn->locals_size + ss.spill_bytes + max_out);
}

static int operand_mentions_vreg(Operand op, int vreg)
{
    if (op.kind == OPND_VREG)
        return op.u.vreg == vreg;
    if (op.kind != OPND_MEM)
        return 0;
    return op.u.mem.base == vreg || op.u.mem.index == vreg;
}

static int instr_uses_vreg(const Instr *ins, int vreg)
{
    if ((ins->op == LIR_CALL && ins->call_indirect &&
         ins->call_reg == vreg) ||
        operand_mentions_vreg(ins->a, vreg) ||
        operand_mentions_vreg(ins->b, vreg))
        return 1;
    for (int i = 0; i < ins->nargs; i++) {
        if (operand_mentions_vreg(ins->call_args[i], vreg))
            return 1;
    }
    return 0;
}

static void replace_operand_vreg(Operand *op, int from, int to)
{
    if (op->kind == OPND_VREG) {
        if (op->u.vreg == from)
            op->u.vreg = to;
        return;
    }
    if (op->kind != OPND_MEM)
        return;
    if (op->u.mem.base == from)
        op->u.mem.base = to;
    if (op->u.mem.index == from)
        op->u.mem.index = to;
}

static void replace_instr_vreg(Instr *ins, int from, int to)
{
    if (lir_instruction_defines_vreg(ins) && ins->dst == from)
        ins->dst = to;
    if (ins->op == LIR_CALL && ins->call_indirect && ins->call_reg == from)
        ins->call_reg = to;
    replace_operand_vreg(&ins->a, from, to);
    replace_operand_vreg(&ins->b, from, to);
    for (int i = 0; i < ins->nargs; i++)
        replace_operand_vreg(&ins->call_args[i], from, to);
}

static Instr fragment_move(int dst, int src)
{
    Instr ins = {0};

    ins.op = LIR_MOV;
    ins.dst = dst;
    ins.a = lir_vreg(src);
    ins.b = lir_none();
    ins.w = LIR_W8;
    return ins;
}

/* Visit every vreg an instruction mentions (definition, indirect callee,
 * operands, call arguments). A vreg used twice is visited twice. */
typedef void (*MentionFn)(void *ctx, int vreg);

static void visit_operand(Operand op, MentionFn fn, void *ctx)
{
    if (op.kind == OPND_VREG) {
        fn(ctx, op.u.vreg);
    } else if (op.kind == OPND_MEM) {
        fn(ctx, op.u.mem.base);
        fn(ctx, op.u.mem.index);
    }
}

static void visit_instr_mentions(const Instr *ins, MentionFn fn, void *ctx)
{
    if (lir_instruction_defines_vreg(ins))
        fn(ctx, ins->dst);
    if (ins->op == LIR_CALL && ins->call_indirect)
        fn(ctx, ins->call_reg);
    visit_operand(ins->a, fn, ctx);
    visit_operand(ins->b, fn, ctx);
    for (int i = 0; i < ins->nargs; i++)
        visit_operand(ins->call_args[i], fn, ctx);
}

/* Every place a split vreg appears, grouped by vreg (CSR layout) and ordered
 * by block, then position, with the terminator last in its block. */
typedef struct {
    int block;
    int node;
} Occurrence;

typedef struct {
    int nv;
    const unsigned char *split;
    int *seen;              /* last occurrence token per vreg */
    int token;
    int *count;             /* per vreg, filled by the counting pass */
    int *fill;              /* per vreg, next write slot */
    Occurrence *occ;        /* NULL while counting */
    int block;
    int node;
} OccScan;

static void occ_mention(void *ctx, int v)
{
    OccScan *sc = ctx;

    if (v < 0 || v >= sc->nv || !sc->split[v] || sc->seen[v] == sc->token)
        return;
    sc->seen[v] = sc->token;
    if (sc->occ)
        sc->occ[sc->fill[v]++] = (Occurrence){sc->block, sc->node};
    else
        sc->count[v]++;
}

static void occ_scan_all(OccScan *sc, LirFn *lf, const int *base)
{
    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];

        sc->block = b;
        for (int i = 0; i < block->ninstr; i++) {
            sc->node = base[b] + i;
            sc->token++;
            visit_instr_mentions(&block->instrs[i], occ_mention, sc);
        }
        sc->node = base[b] + block->ninstr;     /* the terminator */
        sc->token++;
        visit_operand(block->term.a, occ_mention, sc);
        visit_operand(block->term.b, occ_mention, sc);
    }
}

/* Per-block instruction lists the splitter edits in place. Each block gets
 * one node per instruction plus a terminator sentinel; inserted moves take
 * nodes from the tail of the same array. */
typedef struct {
    Instr ins;
    int prev;
    int next;
} SplitNode;

typedef struct {
    SplitNode *nodes;
    int nnodes;
    int *head;
} SplitLists;

static int split_new_node(SplitLists *sl, Instr ins)
{
    int id = sl->nnodes++;

    sl->nodes[id].ins = ins;
    return id;
}

static void split_insert_before(SplitLists *sl, int block, int at, Instr ins)
{
    int id = split_new_node(sl, ins);
    SplitNode *n = &sl->nodes[id];
    int prev = sl->nodes[at].prev;

    n->prev = prev;
    n->next = at;
    sl->nodes[at].prev = id;
    if (prev >= 0)
        sl->nodes[prev].next = id;
    else
        sl->head[block] = id;
}

static void split_insert_after(SplitLists *sl, int after, Instr ins)
{
    int id = split_new_node(sl, ins);
    SplitNode *n = &sl->nodes[id];
    int next = sl->nodes[after].next;

    n->prev = after;
    n->next = next;
    sl->nodes[after].next = id;
    if (next >= 0)
        sl->nodes[next].prev = id;
}

/* Turn each wholly spilled vreg into a stack-resident parent plus ordinary
   fragments for consecutive uses/definitions inside a block.  The parent is
   the canonical value between fragments and on CFG edges, so joins and
   critical edges need no path-specific repair copies.  Keeping consecutive
   touches together avoids reloads within expression chains while still
   shortening fragments enough to relieve local register pressure.

   Time and memory are linear in the instruction count plus the number of
   (vreg, instruction) mentions: occurrences are collected in one pass and
   each split vreg walks only its own.  Two touched instructions are
   consecutive when they are neighbours in the block's list, so moves
   inserted for earlier vregs separate runs just as they would in the
   rewritten array. */
static int materialize_spill_fragments(LirFn *lf, const Liveness *lv,
                                       const AllocResult *first,
                                       unsigned char **force_stack_out,
                                       int **parents_out, int *split_vregs,
                                       int *split_fragments, int *split_moves)
{
    int original_nv = lf->nvreg;
    unsigned char *split = arena_alloc_zeroed((size_t)original_nv);
    int any = 0;

    for (int v = 0; v < original_nv; v++) {
        if (lv->by_vreg[v].end >= 0 && first->vreg_reg[v] < 0 &&
            lir_vreg_precolor(lf, v) < 0 &&
            lir_vreg_class(lf, v) != REG_CLASS_MEMORY) {
            split[v] = 1;
            any = 1;
            (*split_vregs)++;
        }
    }
    if (!any)
        return 0;

    int *base = arena_alloc((size_t)lf->nblocks * sizeof(*base));
    int total = 0;

    for (int b = 0; b < lf->nblocks; b++) {
        base[b] = total;
        total += lf->blocks[b].ninstr + 1;
    }

    OccScan sc = {0};
    sc.nv = original_nv;
    sc.split = split;
    sc.seen = arena_alloc((size_t)original_nv * sizeof(*sc.seen));
    for (int v = 0; v < original_nv; v++)
        sc.seen[v] = -1;
    sc.count = arena_alloc_zeroed((size_t)original_nv * sizeof(*sc.count));
    occ_scan_all(&sc, lf, base);

    int *occ_start = arena_alloc(((size_t)original_nv + 1) * sizeof(int));
    int max_fragments = 0;

    for (int v = 0; v < original_nv; v++) {
        occ_start[v] = max_fragments;
        max_fragments += sc.count[v];
    }
    occ_start[original_nv] = max_fragments;

    sc.fill = arena_alloc((size_t)original_nv * sizeof(*sc.fill));
    memcpy(sc.fill, occ_start, (size_t)original_nv * sizeof(*sc.fill));
    sc.occ = arena_alloc(((size_t)max_fragments + 1) * sizeof(*sc.occ));
    for (int v = 0; v < original_nv; v++)
        sc.seen[v] = -1;
    sc.token = 0;
    occ_scan_all(&sc, lf, base);

    int final_cap = original_nv + max_fragments;
    unsigned char *force_stack = arena_alloc_zeroed((size_t)final_cap);
    int *parents = arena_alloc((size_t)final_cap * sizeof(*parents));
    for (int v = 0; v < final_cap; v++)
        parents[v] = LIR_NO_VREG;
    for (int v = 0; v < original_nv; v++) {
        if (split[v])
            force_stack[v] = 1;
    }

    SplitLists sl;
    sl.nodes = arena_alloc(((size_t)total + 2 * (size_t)max_fragments + 1) *
                           sizeof(*sl.nodes));
    sl.nnodes = total;
    sl.head = arena_alloc((size_t)lf->nblocks * sizeof(*sl.head));
    unsigned char *dirty = arena_alloc_zeroed((size_t)lf->nblocks);

    for (int b = 0; b < lf->nblocks; b++) {
        const LirBlock *block = &lf->blocks[b];
        int n = block->ninstr + 1;

        for (int i = 0; i < n; i++) {
            SplitNode *node = &sl.nodes[base[b] + i];

            memset(&node->ins, 0, sizeof(node->ins));
            if (i < block->ninstr)
                node->ins = block->instrs[i];
            node->prev = i > 0 ? base[b] + i - 1 : -1;
            node->next = i + 1 < n ? base[b] + i + 1 : -1;
        }
        sl.head[b] = base[b];
    }

    for (int v = 0; v < original_nv; v++) {
        int fragment = LIR_NO_VREG;
        int defined = 0;
        int last_real = -1;
        int in_run = 0;

        if (!split[v])
            continue;
        for (int k = occ_start[v]; k < occ_start[v + 1]; k++) {
            int b = sc.occ[k].block;
            int n = sc.occ[k].node;
            int sentinel = base[b] + lf->blocks[b].ninstr;
            int adjacent = k > occ_start[v] && sc.occ[k - 1].block == b &&
                           sl.nodes[n].prev == sc.occ[k - 1].node;

            if (!adjacent) {
                if (in_run && defined && last_real >= 0) {
                    split_insert_after(&sl, last_real,
                                       fragment_move(v, fragment));
                    (*split_moves)++;
                }
                defined = 0;
                last_real = -1;
                fragment = lir_new_vreg_type(lf, lir_vreg_type(lf, v));
                parents[fragment] = v;
                (*split_fragments)++;
                in_run = 1;
                if (n == sentinel ||
                    instr_uses_vreg(&sl.nodes[n].ins, v)) {
                    split_insert_before(&sl, b, n,
                                        fragment_move(fragment, v));
                    (*split_moves)++;
                }
                dirty[b] = 1;
            }
            if (n == sentinel) {
                LirBlock *block = &lf->blocks[b];

                replace_operand_vreg(&block->term.a, v, fragment);
                replace_operand_vreg(&block->term.b, v, fragment);
            } else {
                Instr *ins = &sl.nodes[n].ins;

                if (ins->nargs > 0) {
                    Operand *args = arena_alloc(
                        (size_t)ins->nargs * sizeof(*args));
                    memcpy(args, ins->call_args,
                           (size_t)ins->nargs * sizeof(*args));
                    ins->call_args = args;
                }
                defined |= lir_instruction_defines_vreg(ins) &&
                           ins->dst == v;
                replace_instr_vreg(ins, v, fragment);
                last_real = n;
            }
            /* The run ends at the last occurrence of this block. */
            if (k + 1 == occ_start[v + 1] || sc.occ[k + 1].block != b) {
                if (defined && last_real >= 0) {
                    split_insert_after(&sl, last_real,
                                       fragment_move(v, fragment));
                    (*split_moves)++;
                }
                defined = 0;
                last_real = -1;
                in_run = 0;
            }
        }
    }

    for (int b = 0; b < lf->nblocks; b++) {
        LirBlock *block = &lf->blocks[b];
        int sentinel = base[b] + block->ninstr;
        int count = 0;

        if (!dirty[b])
            continue;
        for (int id = sl.head[b]; id != sentinel; id = sl.nodes[id].next)
            count++;
        Instr *instrs = arena_alloc(((size_t)count + 1) * sizeof(*instrs));
        int i = 0;

        for (int id = sl.head[b]; id != sentinel; id = sl.nodes[id].next)
            instrs[i++] = sl.nodes[id].ins;
        block->instrs = instrs;
        block->ninstr = count;
        block->cap = count + 1;
    }

    *force_stack_out = force_stack;
    *parents_out = parents;
    return 1;
}

void regalloc_linear(LirFn *lf, Function *fn, Liveness *lv,
                     const TargetDesc *td, AllocResult *out)
{

    AllocResult first;
    unsigned char *force_stack = NULL;
    int *parents = NULL;
    int split_vregs = 0;
    int split_fragments = 0;
    int split_moves = 0;

    regalloc_pass(lf, fn, lv, td, NULL, &first);
    if (!materialize_spill_fragments(lf, lv, &first, &force_stack, &parents,
                                     &split_vregs, &split_fragments,
                                     &split_moves)) {
        *out = first;
        return;
    }

    lir_cfg_number_instructions(lf);
    liveness_compute(lf, td, lv);
    regalloc_pass(lf, fn, lv, td, force_stack, out);
    out->fragment_parent = parents;
    out->split_vregs = split_vregs;
    out->split_fragments = split_fragments;
    out->split_moves = split_moves;
}

static int single_overlap_position(const LiveInterval *a,
                                   const LiveInterval *b, int *position)
{
    int found = 0;

    for (int i = 0; i < a->nranges; i++) {
        for (int j = 0; j < b->nranges; j++) {
            int start = a->ranges[i].start > b->ranges[j].start
                ? a->ranges[i].start : b->ranges[j].start;
            int end = a->ranges[i].end < b->ranges[j].end
                ? a->ranges[i].end : b->ranges[j].end;

            if (start > end)
                continue;
            if (start != end || (found && *position != start))
                return 0;
            *position = start;
            found = 1;
        }
    }
    return found;
}

static int coalescing_instruction_at(const LirFn *lf, int a, int b,
                                     int position)
{
    for (int block = 0; block < lf->nblocks; block++) {
        const LirBlock *bb = &lf->blocks[block];

        for (int i = 0; i < bb->ninstr; i++) {
            const Instr *ins = &bb->instrs[i];

            if (ins->position != position)
                continue;
            int src = coalesce_source(ins);
            if ((ins->dst == a && src == b) ||
                (ins->dst == b && src == a))
                return 1;
        }
    }
    return 0;
}

typedef struct {
    int start, end, vreg;
} VerifyRange;

static int verify_range_cmp(const void *a, const void *b)
{
    const VerifyRange *x = a;
    const VerifyRange *y = b;

    if (x->start != y->start)
        return x->start < y->start ? -1 : 1;
    return (x->vreg > y->vreg) - (x->vreg < y->vreg);
}

/* Sweep each register's ranges in start order, keeping only ranges that are
 * still open; each pair of overlapping vregs is checked once per shared
 * range. Valid allocations overlap only at coalescing moves, so the open list
 * stays short. */
static void verify_no_overlaps(const LirFn *lf, const Liveness *lv,
                               const AllocResult *alloc)
{
    int total = 0;

    for (int v = 0; v < lf->nvreg; v++) {
        if (alloc->vreg_reg[v] >= 0 && lir_vreg_precolor(lf, v) < 0)
            total += lv->by_vreg[v].nranges;
    }
    VerifyRange *all = arena_alloc(((size_t)total + 1) * sizeof(*all));
    VerifyRange *open = arena_alloc(((size_t)total + 1) * sizeof(*open));

    for (int phys = 0; phys < PHYS_COUNT; phys++) {
        int n = 0;
        int nopen = 0;

        for (int v = 0; v < lf->nvreg; v++) {
            if (alloc->vreg_reg[v] != phys || lir_vreg_precolor(lf, v) >= 0)
                continue;
            for (int i = 0; i < lv->by_vreg[v].nranges; i++)
                all[n++] = (VerifyRange){lv->by_vreg[v].ranges[i].start,
                                         lv->by_vreg[v].ranges[i].end, v};
        }
        qsort(all, (size_t)n, sizeof(*all), verify_range_cmp);
        for (int i = 0; i < n; i++) {
            int keep = 0;

            for (int j = 0; j < nopen; j++) {
                if (open[j].end >= all[i].start)
                    open[keep++] = open[j];
            }
            nopen = keep;
            for (int j = 0; j < nopen; j++) {
                int u = open[j].vreg;
                int v = all[i].vreg;
                int position;

                if (u == v)
                    continue;
                if (u > v) {
                    int t = u;
                    u = v;
                    v = t;
                }
                if (!single_overlap_position(&lv->by_vreg[u],
                                             &lv->by_vreg[v], &position) ||
                    !coalescing_instruction_at(lf, u, v, position))
                    diag_fatal("register allocation overlaps v%d and v%d",
                               u, v);
            }
            open[nopen++] = all[i];
        }
    }
}

void regalloc_verify(const LirFn *lf, const Liveness *lv,
                     const TargetDesc *td, const AllocResult *alloc)
{
    int registers = 0;
    int spills = 0;
    RegIndex ri;

    reg_index_build(&ri, lf, lv);
    for (int v = 0; v < lf->nvreg; v++) {
        const LiveInterval *iv = &lv->by_vreg[v];
        int phys;

        if (iv->end < 0)
            continue;
        phys = alloc->vreg_reg[v];
        if (phys < 0) {
            if (alloc->vreg_off[v] == 0)
                diag_fatal("register allocation left live v%d unassigned", v);
            if ((-alloc->vreg_off[v]) %
                lir_type_storage_align(lir_vreg_type(lf, v)) != 0)
                diag_fatal("register allocation misaligned spill for v%d", v);
            spills++;
            continue;
        }
        if (lir_vreg_class(lf, v) == REG_CLASS_MEMORY)
            diag_fatal("register allocation assigned memory-only v%d to a register", v);
        registers++;
        {
            RegClass expected = lir_vreg_class(lf, v);
            RegClass actual = phys >= PHYS_XMM0 ? REG_CLASS_XMM : REG_CLASS_GPR;
            if (expected != actual)
                diag_fatal("register allocation assigned v%d to wrong register class", v);
        }
        if (lir_vreg_precolor(lf, v) >= 0) {
            if (phys != lir_vreg_precolor(lf, v))
                diag_fatal("register allocation changed precolored v%d", v);
        } else {
            if (reg_blocked(&ri, phys, iv))
                diag_fatal("register allocation overlaps fixed register for v%d", v);
            if (interval_spans_call(&ri, iv) &&
                (td->caller_saved_mask & (1u << phys)))
                diag_fatal("register allocation keeps v%d in caller-saved register across call", v);
        }
    }
    if (registers != alloc->register_vregs || spills != alloc->spilled_vregs)
        diag_fatal("register allocation metrics are inconsistent");

    verify_no_overlaps(lf, lv, alloc);
}

void regalloc_dump(const LirFn *lf, const AllocResult *alloc,
                   const TargetDesc *td, FILE *out)
{
    fprintf(out, "allocation %s\n", lf->name);
    fprintf(out,
            "  metrics live=%d registers=%d spilled=%d spill-slots=%d "
            "callee-saved=%d range-reuses=%d splits=%d fragments=%d "
            "split-moves=%d outgoing=%d frame=%d\n",
            alloc->live_vregs, alloc->register_vregs, alloc->spilled_vregs,
            alloc->spill_slots, mask_count(alloc->used_callee_saved),
            alloc->range_reuses, alloc->split_vregs, alloc->split_fragments,
            alloc->split_moves, alloc->outgoing_size, alloc->frame_size);
    for (int v = 0; v < lf->nvreg; v++) {
        int parent = alloc->fragment_parent
            ? alloc->fragment_parent[v] : LIR_NO_VREG;

        if (alloc->vreg_reg[v] >= 0) {
            fprintf(out, "  v%d", v);
            if (parent >= 0)
                fprintf(out, " fragment-of=v%d", parent);
            fprintf(out, " = %s\n", td->reg_name(alloc->vreg_reg[v], 8));
        } else if (alloc->vreg_off[v] != 0) {
            fprintf(out, "  v%d", v);
            if (parent >= 0)
                fprintf(out, " fragment-of=v%d", parent);
            fprintf(out, " = stack(%d)\n", alloc->vreg_off[v]);
        }
    }
}
