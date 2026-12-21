/* SPDX-License-Identifier: MIT */

/* sema_enum.c - Enumerator values and enum tags (stored in sema_struct.c). */
#include "sema_enum.h"
#include "sema_typedef.h"
#include "sema_struct.h"
#include "diag.h"
#include "intconst.h"

void enum_const_declare(Enumerator *e, const Enumerator *prev)
{
    long next = prev ? prev->val + 1 : 0;

    e->val = next;
    if (e->value &&
        !int_const_eval(e->value, NULL, int_const_sizeof_type, NULL,
                        &e->val, NULL)) {
        diag_error_at(e->loc,
                      "enumerator value is not an integer constant expression");
        e->val = next;
    }
    typedef_bind_enum_const(e->name, e->val, e->loc);
}

Type *enum_tag_forward(char *tag, SourceLoc loc)
{
    int mismatch = 0;
    Type *ty = struct_tag_find(tag, TAG_ENUM, loc, 0, &mismatch);

    if (mismatch)
        return type_enum(tag);
    if (ty)
        return ty;

    ty = type_enum(tag);
    struct_tag_register(tag, ty, TAG_ENUM, loc);
    return ty;
}

Type *enum_tag_define(char *tag, SourceLoc loc)
{
    int mismatch = 0;
    Type *ty = NULL;

    if (tag)
        ty = struct_tag_find(tag, TAG_ENUM, loc, 1, &mismatch);
    if (ty && !mismatch && ty->is_complete) {
        diag_error_at(loc, "redefinition of enum '%s'", tag);
        return ty;
    }
    if (!ty || mismatch) {
        ty = type_enum(tag);
        if (tag && !mismatch)
            struct_tag_register(tag, ty, TAG_ENUM, loc);
    }

    ty->is_complete = 1;
    return ty;
}
