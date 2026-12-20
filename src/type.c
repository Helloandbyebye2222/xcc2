/* SPDX-License-Identifier: MIT */
#include "type.h"
#include "arena.h"

#include <limits.h>
#include <string.h>
#include <stdio.h>

/* char 1 byte; short 2 bytes; int 4 bytes; long 8 bytes on x86-64 LP64 SysV. */

#define INT_TYPE(w, s, z) { .kind=TY_INT, .width=(w), .sign=(s), .size=(z), .align=(z) }
static Type ty_void          = { .kind=TY_VOID, .align=1 };
static Type ty_char          = INT_TYPE(IW_CHAR, IS_SIGNED, 1);
static Type ty_schar         = INT_TYPE(IW_CHAR, IS_SIGNED, 1);
static Type ty_uchar         = INT_TYPE(IW_CHAR, IS_UNSIGNED, 1);
static Type ty_short         = INT_TYPE(IW_SHORT, IS_SIGNED, 2);
static Type ty_ushort        = INT_TYPE(IW_SHORT, IS_UNSIGNED, 2);
static Type ty_int           = INT_TYPE(IW_INT, IS_SIGNED, 4);
static Type ty_uint          = INT_TYPE(IW_INT, IS_UNSIGNED, 4);
static Type ty_long          = INT_TYPE(IW_LONG, IS_SIGNED, 8);
static Type ty_ulong         = INT_TYPE(IW_LONG, IS_UNSIGNED, 8);
static Type ty_float         = { .kind=TY_FLOAT, .float_width=FW_FLOAT, .size=4, .align=4 };
static Type ty_double        = { .kind=TY_FLOAT, .float_width=FW_DOUBLE, .size=8, .align=8 };
static Type ty_long_double   = { .kind=TY_FLOAT, .float_width=FW_LONG_DOUBLE, .size=16, .align=16 };

Type *type_void(void)           { return &ty_void; }
Type *type_char(void)           { return &ty_char; }
Type *type_short(void)          { return &ty_short; }
Type *type_int(void)            { return &ty_int; }
Type *type_long(void)           { return &ty_long; }
Type *type_signed_char(void)    { return &ty_schar; }
Type *type_unsigned_char(void)  { return &ty_uchar; }
Type *type_unsigned_short(void) { return &ty_ushort; }
Type *type_unsigned_int(void)   { return &ty_uint; }
Type *type_unsigned_long(void)  { return &ty_ulong; }
Type *type_float(void)          { return &ty_float; }
Type *type_double(void)         { return &ty_double; }
Type *type_long_double(void)    { return &ty_long_double; }

Type *type_unqualified(Type *ty)
{
    return ty && ty->kind == TY_QUALIFIED ? ty->base : ty;
}

unsigned type_qualifiers(Type *ty)
{
    return ty && ty->kind == TY_QUALIFIED ? ty->qualifiers : TQ_NONE;
}

int type_is_const(Type *ty)
{
    return (type_qualifiers(ty) & TQ_CONST) != 0;
}

int type_is_volatile(Type *ty)
{
    return (type_qualifiers(ty) & TQ_VOLATILE) != 0;
}

Type *type_qualify(Type *ty, unsigned qualifiers)
{
    Type *t;

    if (!ty || qualifiers == TQ_NONE)
        return ty;
    if (type_is_array(ty))
        return type_array(type_qualify(type_array_elem(ty), qualifiers),
                          type_array_count(ty));
    if (ty->kind == TY_QUALIFIED) {
        qualifiers |= ty->qualifiers;
        ty = ty->base;
    }
    t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_QUALIFIED;
    t->base = ty;
    t->qualifiers = qualifiers;
    t->size = type_size(ty);
    t->align = type_align(ty);
    return t;
}

Type *type_ptr(Type *base)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_PTR;
    t->size = 8;
    t->align = 8;
    t->base = base;
    return t;
}

Type *type_array(Type *elem, int count)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_ARRAY;
    t->base = elem;
    t->count = count;
    t->size = type_size(elem) * count;
    t->align = type_align(elem);
    return t;
}

Type *type_func(Type *ret, Type **params, int nparams, int prototyped,
                int variadic)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_FUNC;
    t->size = 0;
    t->align = 1;
    t->ret = ret;
    t->params = params;
    t->nparams = nparams;
    t->prototyped = prototyped;
    t->variadic = variadic;
    return t;
}

Type *type_typedef_ref(char *name)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_TYPEDEF_REF;
    t->ref_name = name;
    return t;
}

/* An enumerated type. C89 3.5.2.2: an enum has type `int`; xcc keeps a distinct
 * kind for diagnostics but reports int width/sign/rank everywhere. */
Type *type_enum(char *tag)
{
    Type *t = arena_alloc_zeroed(sizeof(Type));
    t->kind = TY_ENUM;
    t->tag = tag;
    t->is_complete = 0;
    t->width = IW_INT;
    t->sign = IS_SIGNED;
    t->size = 4;
    t->align = 4;
    return t;
}

/* ---- predicates ---- */

int type_is_void(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_VOID;
}

int type_is_plain_char(Type *ty)
{
    return type_unqualified(ty) == &ty_char;
}

int type_is_signed_char(Type *ty)
{
    return type_unqualified(ty) == &ty_schar;
}

int type_is_unsigned_char(Type *ty)
{
    return type_unqualified(ty) == &ty_uchar;
}

int type_is_char(Type *ty)
{
    return type_is_plain_char(ty) || type_is_signed_char(ty) ||
           type_is_unsigned_char(ty);
}

int type_is_long(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_INT && ty->width == IW_LONG;
}

int type_is_short(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_INT && ty->width == IW_SHORT;
}

int type_is_integer(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && (ty->kind == TY_INT || ty->kind == TY_ENUM);
}

int type_is_floating(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_FLOAT;
}

int type_is_arithmetic(Type *ty)
{
    return type_is_integer(ty) || type_is_floating(ty);
}

int type_is_signed(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty)
        return 0;
    if (ty->kind == TY_ENUM)
        return 1;
    return ty->kind == TY_INT && ty->sign == IS_SIGNED;
}

int type_is_unsigned(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_INT && ty->sign == IS_UNSIGNED;
}

int type_is_pointer(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_PTR;
}

int type_is_function_pointer(Type *ty)
{
    Type *base = type_ptr_elem(ty);
    return base && type_unqualified(base)->kind == TY_FUNC;
}

int type_is_typedef_ref(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_TYPEDEF_REF;
}

const char *type_typedef_ref_name(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_typedef_ref(ty) ? ty->ref_name : NULL;
}

int type_is_array(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_ARRAY;
}

int type_is_struct(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_STRUCT;
}

int type_is_union(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_UNION;
}

int type_is_record(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION);
}

int type_is_enum(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind == TY_ENUM;
}

int type_struct_is_complete(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_record(ty) && ty->is_complete;
}

const char *type_struct_tag(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_record(ty) ? ty->tag : NULL;
}

static int align_up(int off, int align)
{
    if (align <= 1)
        return off;
    return (off + align - 1) & ~(align - 1);
}

/* Struct layout for x86-64 System V (psABI 3.1.2). Offsets are tracked as a
 * bit position so a bit-field packs right after the previous member, moving
 * to the next 4-byte boundary only when it would straddle one. A following
 * ordinary member starts at the next byte after the last used bit. Each
 * bit-field is still addressed as the aligned 4-byte unit that holds it
 * (offset, bit_offset 0..31), which is what lowering and initializers use.
 * Named bit-fields give the struct int alignment; unnamed ones and `: 0` do
 * not (matches gcc). */
void type_struct_layout(Type *ty)
{
    long bitpos = 0;
    int max_align = 1;

    ty = type_unqualified(ty);
    if (!type_is_record(ty))
        return;

    /* Union: every member (bit-field or not) starts at offset 0; the object is
     * as large as its widest member, aligned to the strictest member. */
    if (type_is_union(ty)) {
        int sz = 0;

        for (int i = 0; i < ty->nmembers; i++) {
            Member *m = &ty->members[i];
            int ma = type_align(m->ty);
            int ms = m->is_bitfield ? (int)sizeof(int) : type_size(m->ty);

            m->offset = 0;
            m->bit_offset = 0;
            if (m->is_bitfield && (!m->name || m->bit_width == 0)) {
                /* Unnamed: occupies its bytes but sets no alignment. */
                int nb = (m->bit_width + 7) / 8;

                if (nb > sz)
                    sz = nb;
                continue;
            }
            if (ma > max_align)
                max_align = ma;
            if (ms > sz)
                sz = ms;
        }
        ty->align = max_align > 0 ? max_align : 1;
        ty->size = sz > 0 ? align_up(sz, ty->align) : 0;
        return;
    }

    for (int i = 0; i < ty->nmembers; i++) {
        Member *m = &ty->members[i];

        if (m->is_bitfield) {
            int width = m->bit_width;
            int unit_bits = (int)sizeof(int) * 8;

            if (width == 0) {
                bitpos = (bitpos + unit_bits - 1) / unit_bits * unit_bits;
                m->offset = (int)(bitpos / 8);
                m->bit_offset = 0;
                continue;
            }
            if (bitpos % unit_bits + width > unit_bits)
                bitpos = (bitpos + unit_bits - 1) / unit_bits * unit_bits;

            m->offset = (int)(bitpos / unit_bits) * (int)sizeof(int);
            m->bit_offset = (int)(bitpos % unit_bits);
            bitpos += width;
            if (m->name && (int)sizeof(int) > max_align)
                max_align = (int)sizeof(int);
        } else {
            int ma = type_align(m->ty);
            int off = (int)((bitpos + 7) / 8);

            if (ma > max_align)
                max_align = ma;
            off = align_up(off, ma);
            m->offset = off;
            m->bit_offset = 0;
            bitpos = ((long)off + type_size(m->ty)) * 8;
        }
    }

    ty->align = max_align > 0 ? max_align : 1;
    {
        int end = (int)((bitpos + 7) / 8);

        ty->size = end > 0 ? align_up(end, ty->align) : 0;
    }
}

/* Structs with more members than this get a hash index on first lookup;
 * smaller ones are cheaper to scan. */
#define MEMBER_INDEX_MIN 16

static unsigned name_hash(const char *s)
{
    unsigned h = 2166136261u;

    for (; *s; s++)
        h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

/* Open-addressing table of member indices (-1 = empty). The first member
 * with a given name wins, matching a front-to-back scan. Rebuilt if the
 * member array changes, which only happens when a struct is completed. */
static void member_index_build(Type *ty)
{
    int cap = 16;

    while (cap < 2 * ty->nmembers)
        cap *= 2;
    ty->member_hash = arena_alloc((size_t)cap * sizeof(int));
    for (int i = 0; i < cap; i++)
        ty->member_hash[i] = -1;
    ty->member_hash_cap = cap;
    for (int i = 0; i < ty->nmembers; i++) {
        const char *n = ty->members[i].name;
        unsigned h;

        if (!n)
            continue;
        h = name_hash(n) & (unsigned)(cap - 1);
        while (ty->member_hash[h] >= 0 &&
               strcmp(ty->members[ty->member_hash[h]].name, n) != 0)
            h = (h + 1) & (unsigned)(cap - 1);
        if (ty->member_hash[h] < 0)
            ty->member_hash[h] = i;
    }
    ty->member_hash_of = ty->members;
    ty->member_hash_n = ty->nmembers;
}

Member *type_struct_member(Type *ty, const char *name, int *out_index)
{
    ty = type_unqualified(ty);
    if (!type_is_record(ty) || !name)
        return NULL;

    if (ty->nmembers > MEMBER_INDEX_MIN) {
        unsigned mask;
        unsigned h;

        if (ty->member_hash_of != ty->members ||
            ty->member_hash_n != ty->nmembers)
            member_index_build(ty);
        mask = (unsigned)(ty->member_hash_cap - 1);
        for (h = name_hash(name) & mask; ty->member_hash[h] >= 0;
             h = (h + 1) & mask) {
            int i = ty->member_hash[h];

            if (strcmp(ty->members[i].name, name) == 0) {
                if (out_index)
                    *out_index = i;
                return &ty->members[i];
            }
        }
        return NULL;
    }

    for (int i = 0; i < ty->nmembers; i++) {
        if (ty->members[i].name && strcmp(ty->members[i].name, name) == 0) {
            if (out_index)
                *out_index = i;
            return &ty->members[i];
        }
    }
    return NULL;
}

int type_is_scalar(Type *ty)
{
    return type_is_arithmetic(ty) || type_is_pointer(ty);
}

static int type_cast_member_ty_ok(Type *ty)
{
    if (type_is_scalar(ty))
        return 1;
    if (type_is_array(ty)) {
        Type *elem = type_array_elem(ty);
        return elem && type_is_scalar(elem);
    }
    return 0;
}

/* C89 3.3.4: cast target may be void, scalar, or a struct whose members are
 * scalars or arrays of scalars only. */
int type_cast_target_ok(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty)
        return 0;
    if (type_is_void(ty) || type_is_scalar(ty))
        return 1;
    if (!type_is_struct(ty) || !type_struct_is_complete(ty))
        return 0;

    for (int i = 0; i < ty->nmembers; i++) {
        Member *m = &ty->members[i];

        if (m->is_bitfield) {
            if (!type_is_integer(m->ty))
                return 0;
            continue;
        }
        if (!type_cast_member_ty_ok(m->ty))
            return 0;
    }
    return 1;
}

int type_is_object(Type *ty)
{
    ty = type_unqualified(ty);
    return ty && ty->kind != TY_VOID && ty->kind != TY_FUNC;
}

int type_is_complete(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty || type_is_void(ty) || ty->kind == TY_FUNC || type_is_typedef_ref(ty))
        return 0;
    if (type_is_pointer(ty))
        return 1;
    if (type_is_record(ty) || type_is_enum(ty))
        return ty->is_complete;
    if (type_is_array(ty) && type_array_count(ty) == 0)
        return 0;
    if (type_is_array(ty) && !type_is_complete(type_array_elem(ty)))
        return 0;
    return 1;
}

static int type_contains_const(Type *ty)
{
    Type *u;

    if (!ty)
        return 0;
    if (type_is_const(ty))
        return 1;
    u = type_unqualified(ty);
    if (type_is_array(u))
        return type_contains_const(type_array_elem(u));
    if (type_is_record(u)) {
        for (int i = 0; i < u->nmembers; i++)
            if (type_contains_const(u->members[i].ty))
                return 1;
    }
    return 0;
}

int type_is_modifiable_object(Type *ty)
{
    return ty && !type_is_array(ty) && type_is_object(ty) &&
           type_is_complete(ty) && !type_contains_const(ty);
}

/* ---- relations ---- */

int type_same(Type *a, Type *b)
{
    if (a == b)
        return 1;
    if (!a || !b || type_qualifiers(a) != type_qualifiers(b))
        return 0;
    a = type_unqualified(a);
    b = type_unqualified(b);
    if (a == b)
        return 1;
    if (a->kind != b->kind)
        return 0;

    switch (a->kind) {
    case TY_QUALIFIED:
        return 0;
    case TY_VOID:
        return 1;
    case TY_INT:
        if (type_is_char(a) || type_is_char(b)) {
            if (!type_is_char(a) || !type_is_char(b))
                return 0;
            return a == b;
        }
        return a->width == b->width && a->sign == b->sign;
    case TY_FLOAT:
        return a->float_width == b->float_width;
    case TY_PTR:
        return type_same(a->base, b->base);
    case TY_ARRAY:
        return (a->count == b->count || a->count == 0 || b->count == 0) &&
               type_same(a->base, b->base);
    case TY_FUNC:
        if (!type_same(a->ret, b->ret))
            return 0;
        if (a->prototyped && b->prototyped) {
            if (a->variadic != b->variadic || a->nparams != b->nparams)
                return 0;
            for (int i = 0; i < a->nparams; i++)
                if (!type_same(a->params[i], b->params[i]))
                    return 0;
        } else if (a->prototyped || b->prototyped) {
            Type *proto = a->prototyped ? a : b;

            if (proto->variadic)
                return 0;

            /* A prototype is compatible with an old-style `()` declaration
             * only when every parameter is unchanged by the default argument
             * promotions (C89 3.5.4.3). */
            for (int i = 0; i < proto->nparams; i++) {
                if (type_same(type_unqualified(proto->params[i]), type_float()))
                    return 0;
                /* xcc's enum representation and promotion type are int. */
                if (type_is_enum(proto->params[i]))
                    continue;
                if (!type_same(proto->params[i],
                               type_int_promote(proto->params[i])))
                    return 0;
            }
        }
        return 1;
    case TY_TYPEDEF_REF:
        return a->ref_name && b->ref_name &&
               strcmp(a->ref_name, b->ref_name) == 0;
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM:
        /* Tagged and anonymous aggregate types have identity, not structural
         * or name-based equivalence. Canonical declarations share Type *. */
        return 0;
    }
    return 0;
}

static int pointed_types_compatible(Type *a, Type *b)
{
    Type *ua = type_unqualified(a);
    Type *ub = type_unqualified(b);

    if (type_is_void(ua) || type_is_void(ub))
        return type_is_object(ua) || type_is_object(ub) ||
               (type_is_void(ua) && type_is_void(ub));
    return type_same(ua, ub);
}

int type_compatible(Type *a, Type *b)
{
    if (type_same(a, b))
        return 1;

    if (type_is_pointer(a) && type_is_pointer(b)) {
        Type *abase = type_ptr_elem(a);
        Type *bbase = type_ptr_elem(b);

        if (abase && type_unqualified(abase)->kind == TY_FUNC) {
            if (!bbase || type_unqualified(bbase)->kind != TY_FUNC)
                return 0;
            return type_same(abase, bbase);
        }
        if (bbase && type_unqualified(bbase)->kind == TY_FUNC)
            return 0;
        return pointed_types_compatible(abase, bbase);
    }
    return 0;
}

int type_assignable(Type *dst, Type *src)
{
    if (!dst || !src)
        return 0;

    if (type_is_array(dst) || type_is_array(src))
        return 0;

    if (type_is_arithmetic(dst) && type_is_arithmetic(src))
        return 1;

    if (type_is_pointer(dst) && type_is_pointer(src))
        return (type_qualifiers(type_ptr_elem(src)) &
                ~type_qualifiers(type_ptr_elem(dst))) == 0 &&
               pointed_types_compatible(type_ptr_elem(dst),
                                          type_ptr_elem(src));

    if (type_is_record(dst) && type_is_record(src))
        return type_same(type_unqualified(dst), type_unqualified(src));

    return 0;
}

/* ---- queries ---- */

int type_int_width(Type *ty)
{
    TypeIntInfo info;
    return type_int_info(ty, &info) ? info.width : 0;
}

static long sign_extend_masked(unsigned long v, int bits)
{
    unsigned long mask;
    unsigned long sign;

    if (bits >= 8 * (int)sizeof(long))
        return (long)v;

    mask = (1UL << bits) - 1;
    sign = 1UL << (bits - 1);
    v &= mask;
    if (v & sign)
        return -(long)((~v & mask) + 1);
    return (long)v;
}

long type_convert_const(long v, Type *ty)
{
    TypeIntInfo info;
    int bits;
    unsigned long uv;

    if (!type_int_info(ty, &info))
        return v;

    bits = info.width * 8;
    uv = (unsigned long)v;

    if (!info.is_signed) {
        if (info.width >= 8)
            return (long)uv;
        return (long)(uv & ((1UL << bits) - 1));
    }

    return sign_extend_masked(uv, bits);
}

long type_convert_const_from(long v, Type *src, Type *dst)
{
    return type_convert_const(type_convert_const(v, src), dst);
}

int type_int_rank(Type *ty)
{
    TypeIntInfo info;
    return type_int_info(ty, &info) ? info.rank : 0;
}

int type_int_info(Type *ty, TypeIntInfo *out)
{
    ty = type_unqualified(ty);
    if (!ty || (ty->kind != TY_INT && ty->kind != TY_ENUM))
        return 0;

    /* C89 3.5.2.2: an enumeration has type int. */
    if (ty->kind == TY_ENUM) {
        if (out) {
            out->width = 4;
            out->rank = 3;
            out->is_signed = 1;
        }
        return 1;
    }

    if (out)
        out->is_signed = type_is_signed(ty) && !type_is_plain_char(ty);

    switch (ty->width) {
    case IW_CHAR:
        if (out) {
            out->width = 1;
            out->rank = 1;
        }
        return 1;
    case IW_SHORT:
        if (out) {
            out->width = 2;
            out->rank = 2;
        }
        return 1;
    case IW_INT:
        if (out) {
            out->width = 4;
            out->rank = 3;
        }
        return 1;
    case IW_LONG:
        if (out) {
            out->width = 8;
            out->rank = 4;
        }
        return 1;
    }
    return 0;
}

int type_scalar_info(Type *ty, TypeScalarInfo *out)
{
    TypeIntInfo ii;

    if (type_int_info(ty, &ii)) {
        if (out) {
            out->width = ii.width;
            out->is_signed = ii.is_signed;
            out->rank = ii.rank;
            out->is_integer = 1;
            out->is_pointer = 0;
        }
        return 1;
    }

    if (type_is_pointer(ty)) {
        if (out) {
            out->width = 8;
            out->is_signed = 0;
            out->rank = 0;
            out->is_integer = 0;
            out->is_pointer = 1;
        }
        return 1;
    }

    return 0;
}

static Type *type_unsigned_same_width(Type *ty)
{
    ty = type_unqualified(ty);
    switch (ty->width) {
    case IW_CHAR:  return type_unsigned_char();
    case IW_SHORT: return type_unsigned_short();
    case IW_INT:   return type_unsigned_int();
    case IW_LONG:  return type_unsigned_long();
    }
    return type_unsigned_int();
}

/* C89 3.2.1.1 integral promotion: narrow integers promote to int when int can
 * represent every value of the original type; otherwise unsigned int.
 * On LP64 xcc, int holds every char/short value (signed or unsigned). */
Type *type_int_promote(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty)
        return ty;
    if (ty->kind == TY_ENUM)   /* an enum promotes to int */
        return type_int();
    if (ty->kind != TY_INT)
        return ty;
    if (ty->width == IW_CHAR || ty->width == IW_SHORT)
        return type_int();
    return ty;
}

/* C89 3.3.8 usual arithmetic conversions. */
Type *type_arith_convert(Type *a, Type *b)
{
    Type *signed_ty;
    Type *unsigned_ty;
    int rank_u;
    int rank_s;

    if (type_is_floating(a) || type_is_floating(b)) {
        if ((type_is_floating(a) && type_unqualified(a)->float_width == FW_LONG_DOUBLE) ||
            (type_is_floating(b) && type_unqualified(b)->float_width == FW_LONG_DOUBLE))
            return type_long_double();
        if ((type_is_floating(a) && type_unqualified(a)->float_width == FW_DOUBLE) ||
            (type_is_floating(b) && type_unqualified(b)->float_width == FW_DOUBLE))
            return type_double();
        return type_float();
    }
    a = type_int_promote(a);
    b = type_int_promote(b);
    if (!a || !b || !type_is_integer(a) || !type_is_integer(b))
        return type_int();

    if (type_is_signed(a) == type_is_signed(b)) {
        if (type_int_rank(a) >= type_int_rank(b))
            return a;
        return b;
    }

    signed_ty = type_is_signed(a) ? a : b;
    unsigned_ty = type_is_signed(a) ? b : a;
    rank_s = type_int_rank(signed_ty);
    rank_u = type_int_rank(unsigned_ty);

    if (rank_u > rank_s)
        return unsigned_ty;
    if (rank_s > rank_u)
        return signed_ty;

    /* Same rank, mixed sign (e.g. int vs unsigned int). */
    return type_unsigned_same_width(signed_ty);
}

/* C89 3.1.5: hexadecimal/octal constant typing (no suffix). */
Type *type_classify_hex_constant(unsigned long v)
{
    if (v <= (unsigned long)INT_MAX)
        return type_int();
    if (v <= (unsigned long)UINT_MAX)
        return type_unsigned_int();
    if (v <= (unsigned long)LONG_MAX)
        return type_long();
    return type_unsigned_long();
}

Type *type_classify_octal_constant(unsigned long v)
{
    return type_classify_hex_constant(v);
}

Type *type_classify_integer_constant(long v, int has_long_suffix,
                                     int has_unsigned_suffix,
                                     int is_nondecimal)
{
    if (has_unsigned_suffix) {
        if (has_long_suffix || (unsigned long)v > (unsigned long)UINT_MAX)
            return type_unsigned_long();
        return type_unsigned_int();
    }
    if (has_long_suffix) {
        /* The candidate types for an L-suffixed hexadecimal or octal
         * constant are long, unsigned long.  Decimal L has only long in
         * XCC's supported C89 integer set. */
        if (is_nondecimal && (unsigned long)v > (unsigned long)LONG_MAX)
            return type_unsigned_long();
        return type_long();
    }
    if (is_nondecimal)
        return type_classify_hex_constant((unsigned long)v);
    if (v >= -2147483647L - 1L && v <= 2147483647L)
        return type_int();
    return type_long();
}

int type_size(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty)
        return 0;
    if (ty->kind == TY_INT)
        return type_int_width(ty);
    return ty->size;
}

int type_align(Type *ty)
{
    ty = type_unqualified(ty);
    if (!ty)
        return 1;
    if (ty->kind == TY_INT)
        return type_int_width(ty);
    return ty->align;
}

Type *type_decay(Type *ty)
{
    if (type_is_array(ty))
        return type_ptr(type_array_elem(ty));
    if (ty && type_unqualified(ty)->kind == TY_FUNC)
        return type_ptr(ty);
    return ty;
}

Type *type_array_elem(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_array(ty) ? ty->base : NULL;
}

int type_array_count(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_array(ty) ? ty->count : 0;
}

Type *type_ptr_elem(Type *ty)
{
    ty = type_unqualified(ty);
    return type_is_pointer(ty) ? ty->base : NULL;
}

static const char *int_base_name(Type *ty)
{
    switch (ty->width) {
    case IW_CHAR:  return "char";
    case IW_SHORT: return "short";
    case IW_INT:   return "int";
    case IW_LONG:  return "long";
    }
    return "integer";
}

const char *type_name(Type *ty)
{
    unsigned qualifiers;

    if (!ty)
        return "<null>";

    qualifiers = type_qualifiers(ty);
    if (qualifiers != TQ_NONE) {
        const char *inner = type_name(type_unqualified(ty));
        const char *prefix = qualifiers == (TQ_CONST | TQ_VOLATILE)
            ? "const volatile "
            : (qualifiers & TQ_CONST) ? "const " : "volatile ";
        size_t n = strlen(prefix) + strlen(inner) + 1;
        char *buf = arena_alloc(n);
        snprintf(buf, n, "%s%s", prefix, inner);
        return buf;
    }

    switch (ty->kind) {
    case TY_QUALIFIED:
        return "<qualified-type>";
    case TY_VOID: return "void";
    case TY_INT: {
        if (type_is_signed_char(ty))
            return "signed char";
        const char *base = int_base_name(ty);
        if (type_is_unsigned(ty)) {
            size_t n = strlen(base) + 10;
            char *buf = arena_alloc(n);
            snprintf(buf, n, "unsigned %s", base);
            return buf;
        }
        return base;
    }
    case TY_FLOAT:
        switch (ty->float_width) {
        case FW_FLOAT:       return "float";
        case FW_DOUBLE:      return "double";
        case FW_LONG_DOUBLE: return "long double";
        }
        return "<floating-type>";
    case TY_PTR: {
        if (ty->base && ty->base->kind == TY_FUNC) {
            Type *fn = ty->base;
            const char *ret = type_name(fn->ret);
            size_t n = strlen(ret) + 16;

            if (!fn->prototyped)
                n += 4;
            else if (fn->nparams == 0)
                n += 6;
            else {
                for (int i = 0; i < fn->nparams; i++)
                    n += strlen(type_name(fn->params[i])) + 2;
                if (fn->variadic)
                    n += 5;
            }

            char *buf = arena_alloc(n);
            int pos = snprintf(buf, n, "%s (*)(", ret);

            if (!fn->prototyped)
                pos += snprintf(buf + pos, n - (size_t)pos, ")");
            else if (fn->nparams == 0)
                pos += snprintf(buf + pos, n - (size_t)pos, "void)");
            else {
                for (int i = 0; i < fn->nparams; i++) {
                    if (i > 0)
                        pos += snprintf(buf + pos, n - (size_t)pos, ", ");
                    pos += snprintf(buf + pos, n - (size_t)pos, "%s",
                                    type_name(fn->params[i]));
                }
                if (fn->variadic)
                    snprintf(buf + pos, n - (size_t)pos, ", ...");
                pos = (int)strlen(buf);
                snprintf(buf + pos, n - (size_t)pos, ")");
            }
            return buf;
        }
        const char *inner = type_name(ty->base);
        size_t n = strlen(inner) + 3;
        char *buf = arena_alloc(n);
        snprintf(buf, n, "%s *", inner);
        return buf;
    }
    case TY_ARRAY: {
        const char *inner = type_name(ty->base);
        size_t n = strlen(inner) + 32;
        char *buf = arena_alloc(n);
        snprintf(buf, n, "%s[%d]", inner, ty->count);
        return buf;
    }
    case TY_FUNC:
        return type_func_sig(ty);
    case TY_TYPEDEF_REF:
        return ty->ref_name ? ty->ref_name : "<typedef-ref>";
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM: {
        const char *kw = ty->kind == TY_STRUCT ? "struct"
                       : ty->kind == TY_UNION  ? "union"
                                               : "enum";
        const char *tag = ty->tag ? ty->tag : "<anon>";
        size_t n = strlen(kw) + strlen(tag) + 2;
        char *buf = arena_alloc(n);
        snprintf(buf, n, "%s %s", kw, tag);
        return buf;
    }
    }
    return "<type>";
}

const char *type_func_sig(Type *ty)
{
    char *buf;
    size_t n;
    int pos;

    if (!ty || ty->kind != TY_FUNC)
        return type_name(ty);

    if (!ty->prototyped) {
        n = strlen(type_name(ty->ret)) + 3;
        buf = arena_alloc(n);
        snprintf(buf, n, "%s()", type_name(ty->ret));
        return buf;
    }

    if (ty->nparams == 0) {
        n = strlen(type_name(ty->ret)) + 8;
        buf = arena_alloc(n);
        snprintf(buf, n, "%s(void)", type_name(ty->ret));
        return buf;
    }

    n = strlen(type_name(ty->ret)) + 3;
    for (int i = 0; i < ty->nparams; i++)
        n += strlen(type_name(ty->params[i])) + 2;
    if (ty->variadic)
        n += 5;

    buf = arena_alloc(n);
    pos = snprintf(buf, n, "%s(", type_name(ty->ret));
    for (int i = 0; i < ty->nparams; i++) {
        if (i > 0)
            pos += snprintf(buf + pos, n - (size_t)pos, ", ");
        pos += snprintf(buf + pos, n - (size_t)pos, "%s",
                        type_name(ty->params[i]));
    }
    if (ty->variadic)
        pos += snprintf(buf + pos, n - (size_t)pos, ", ...");
    snprintf(buf + pos, n - (size_t)pos, ")");
    return buf;
}

/* Not implemented: -Wsign-compare and narrowing warnings for
 * unsigned-to-signed assignment. */
