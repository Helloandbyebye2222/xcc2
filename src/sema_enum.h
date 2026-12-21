/* SPDX-License-Identifier: MIT */
#ifndef XCC_SEMA_ENUM_H
#define XCC_SEMA_ENUM_H

#include "ast.h"

/* C89 enum tags (3.5.2.3) and enumerator constants (3.5.2.2).
 * Enumerators are int constants living in the ordinary identifier namespace. */

void enum_reset(void);

/* `enum Tag` with no body: look up an existing tag or create an incomplete one. */
Type *enum_tag_forward(char *tag, SourceLoc loc);

/* Evaluate `e` (following `prev`, or first if NULL) and bind it at once, so
 * that later enumerators can use it. */
void enum_const_declare(Enumerator *e, const Enumerator *prev);

/* `enum [Tag] { list }`: define the enumeration. `tag` may be NULL for an
 * anonymous enum. Returns the completed TY_ENUM. */
Type *enum_tag_define(char *tag, SourceLoc loc);

#endif /* XCC_SEMA_ENUM_H */
