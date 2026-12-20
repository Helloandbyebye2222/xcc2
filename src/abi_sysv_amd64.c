/* SPDX-License-Identifier: MIT */

/* abi_sysv_amd64.c - System V AMD64 ABI classification for call arguments and returns.
 *
 * Decides whether an argument or return value uses GPRs, the stack, or an
 * sret pointer. abi_classify_record is the per-eightbyte classifier; the
 * older size-based plans remain until callers migrate. */
#include "abi_sysv_amd64.h"
#include <string.h>

static int align_up(int n, int align)
{
    if (align <= 1)
        return n;
    return (n + align - 1) & ~(align - 1);
}

int abi_type_is_record_pass(Type *ty)
{
    return type_is_record(ty) && type_struct_is_complete(ty);
}

/* Merge rule (psABI 3.2.3 step 4): INTEGER beats SSE, SSE beats NO_CLASS. */
static void abi_class_merge(AbiClass *slot, AbiClass add)
{
    if (*slot == ABI_CLASS_INTEGER || add == ABI_CLASS_NONE)
        return;
    if (add == ABI_CLASS_INTEGER || *slot == ABI_CLASS_NONE)
        *slot = add;
}

static void abi_class_range(AbiClass cls[2], int first, int last, AbiClass c)
{
    for (int b = first / 8; b <= last / 8 && b < 2; b++)
        abi_class_merge(&cls[b], c);
}

/* Classify every scalar by its real byte offset, flattening arrays, nested
 * records and unions.  Returns 0 when the type forces MEMORY. */
static int abi_classify_walk(Type *ty, int base, AbiClass cls[2])
{
    ty = type_unqualified(ty);
    if (type_is_floating(ty)) {
        if (type_size(ty) > 8)      /* long double: class X87 */
            return 0;
        abi_class_range(cls, base, base + type_size(ty) - 1, ABI_CLASS_SSE);
        return 1;
    }
    if (type_is_array(ty)) {
        Type *elem = type_array_elem(ty);
        int esz = type_size(elem);

        for (int i = 0; i < type_array_count(ty); i++)
            if (!abi_classify_walk(elem, base + i * esz, cls))
                return 0;
        return 1;
    }
    if (type_is_record(ty)) {
        for (int i = 0; i < ty->nmembers; i++) {
            Member *m = &ty->members[i];

            if (m->is_bitfield) {
                if (m->bit_width == 0)
                    continue;
                abi_class_range(cls, base + m->offset + m->bit_offset / 8,
                                base + m->offset +
                                (m->bit_offset + m->bit_width - 1) / 8,
                                ABI_CLASS_INTEGER);
            } else if (!abi_classify_walk(m->ty, base + m->offset, cls)) {
                return 0;
            }
        }
        return 1;
    }
    /* integers, pointers, enums */
    if (type_size(ty) > 0)
        abi_class_range(cls, base, base + type_size(ty) - 1,
                        ABI_CLASS_INTEGER);
    return 1;
}

/* Compat mode is process-wide because the driver sets it once before any
 * translation unit is compiled; it is not consulted outside the classifier. */
static AbiCompat abi_compat_mode = ABI_COMPAT_CURRENT;

int abi_compat_parse(const char *name, AbiCompat *out)
{
    if (strcmp(name, "current") == 0)
        *out = ABI_COMPAT_CURRENT;
    else if (strcmp(name, "gcc-4.3") == 0)
        *out = ABI_COMPAT_GCC_4_3;
    else
        return 0;
    return 1;
}

void abi_compat_set(AbiCompat mode)
{
    abi_compat_mode = mode;
}

AbiCompat abi_compat_get(void)
{
    return abi_compat_mode;
}

void abi_classify_record(Type *ty, AbiRecordPlan *out)
{
    AbiClass cls[2] = { ABI_CLASS_NONE, ABI_CLASS_NONE };
    int sz = type_size(ty);

    out->size = sz;
    out->memory = 0;
    out->neb = 0;
    out->cls[0] = out->cls[1] = ABI_CLASS_NONE;
    out->bytes[0] = out->bytes[1] = 0;
    out->ngpr = out->nsse = 0;

    if (sz > 16 || !abi_classify_walk(ty, 0, cls)) {
        out->memory = 1;
        return;
    }
    out->neb = sz > 8 ? 2 : 1;
    for (int i = 0; i < out->neb; i++) {
        /* A zero-size record keeps the legacy one-GPR plan. */
        AbiClass c = (sz == 0 || cls[i] == ABI_CLASS_INTEGER)
                     ? ABI_CLASS_INTEGER : ABI_CLASS_SSE;

        out->cls[i] = c;
        out->bytes[i] = sz - i * 8 < 8 ? sz - i * 8 : 8;
        if (c == ABI_CLASS_INTEGER)
            out->ngpr++;
        else
            out->nsse++;
    }
}

/* All-or-nothing: if either pool is short the whole record goes on the
 * stack, while later scalar arguments may still use what remains. */
int abi_record_fits(const AbiRecordPlan *plan, int gpr_used, int sse_used)
{
    if (!plan || plan->memory || gpr_used < 0 || sse_used < 0)
        return 0;
    return plan->ngpr <= 6 - gpr_used && plan->nsse <= 8 - sse_used;
}

/* The size-based plans are thin views of the classifier.  Records that
 * contain long double members are MEMORY (ABI_ARG_STACK); scalars keep the
 * old size-only rule. */
void abi_arg_plan(Type *ty, AbiArgPlan *out)
{
    AbiRecordPlan rp;

    if (!type_is_record(ty)) {      /* scalars keep the size-only rule */
        int sz = type_size(ty);

        out->size = sz;
        out->kind = sz <= 8 ? ABI_ARG_GPR : sz <= 16 ? ABI_ARG_GPR_PAIR
                                                      : ABI_ARG_STACK;
        out->ngpr = sz <= 8 ? 1 : sz <= 16 ? 2 : 0;
        return;
    }
    abi_classify_record(ty, &rp);
    out->size = rp.size;
    out->kind = rp.memory ? ABI_ARG_STACK
              : rp.neb == 2 ? ABI_ARG_GPR_PAIR : ABI_ARG_GPR;
    out->ngpr = rp.memory ? 0 : rp.neb;
}

/* A record returns in %st0 when its whole content is one long double at
 * offset 0 (psABI 3.2.3: a lone X87 eightbyte pair).  Flatten the record: any
 * other scalar, a bit-field, or a long double at another offset disqualifies
 * it.  A union of long doubles qualifies because every member sits at 0. */
static int abi_x87_walk(Type *ty, int base, int *count)
{
    ty = type_unqualified(ty);
    if (type_is_floating(ty)) {
        if (type_size(ty) <= 8 || base != 0)
            return 0;
        (*count)++;
        return 1;
    }
    if (type_is_array(ty)) {
        Type *elem = type_array_elem(ty);

        for (int i = 0; i < type_array_count(ty); i++)
            if (!abi_x87_walk(elem, base + i * type_size(elem), count))
                return 0;
        return 1;
    }
    if (type_is_record(ty)) {
        for (int i = 0; i < ty->nmembers; i++) {
            Member *m = &ty->members[i];

            if (m->is_bitfield) {
                if (m->bit_width == 0)
                    continue;
                return 0;
            }
            if (!abi_x87_walk(m->ty, base + m->offset, count))
                return 0;
        }
        return 1;
    }
    return type_size(ty) == 0;
}

static int abi_record_is_x87_return(Type *ty)
{
    int count = 0;

    return abi_x87_walk(ty, 0, &count) && count > 0;
}

void abi_ret_plan(Type *ty, AbiRetPlan *out)
{
    AbiRecordPlan rp;

    if (!type_is_record(ty)) {      /* scalars keep the size-only rule */
        int sz = type_size(ty);

        out->size = sz;
        out->kind = sz <= 8 ? ABI_RET_GPR : sz <= 16 ? ABI_RET_GPR_PAIR
                                                     : ABI_RET_SRET;
        return;
    }
    abi_classify_record(ty, &rp);
    out->size = rp.size;
    if (rp.memory && abi_record_is_x87_return(ty)) {
        out->kind = ABI_RET_X87;
        return;
    }
    out->kind = rp.memory ? ABI_RET_SRET
              : rp.neb == 2 ? ABI_RET_GPR_PAIR : ABI_RET_GPR;
}

int abi_stack_arg_bytes(int size)
{
    return align_up(size, 8);
}

int abi_stack_arg_align(Type *ty)
{
    return type_align(ty) >= 16 ? 16 : 8;
}

int abi_arg_fits_gprs(const AbiArgPlan *plan, int used, int available)
{
    if (!plan || plan->kind == ABI_ARG_STACK || used < 0 || available < 0)
        return 0;
    return plan->ngpr <= available - used;
}
