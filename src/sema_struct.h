/* SPDX-License-Identifier: MIT */
#ifndef XCC_SEMA_STRUCT_H
#define XCC_SEMA_STRUCT_H

#include "ast.h"

/* The C89 tag namespace (3.1.2.3), shared by struct, union and enum tags and
 * scoped like blocks. One canonical Type * per declared tag. */

typedef enum { TAG_STRUCT, TAG_UNION, TAG_ENUM } TagKind;

void struct_tag_reset(void);
void struct_tag_enter_scope(void);
void struct_tag_leave_scope(void);

/* `struct Tag;` / `union Tag;` — forward declaration (incomplete). */
Type *struct_tag_forward(char *tag, SourceLoc loc);
Type *union_tag_forward(char *tag, SourceLoc loc);

/* `struct Tag;` alone: declare in the current scope. */
Type *struct_tag_declare(char *tag, SourceLoc loc);
Type *union_tag_declare(char *tag, SourceLoc loc);

/* `struct Tag { ... }` / `union Tag { ... }` — complete or error on redef. */
Type *struct_tag_define(char *tag, StructField *fields, SourceLoc loc);
Type *union_tag_define(char *tag, StructField *fields, SourceLoc loc);

/* Lookup an existing tag (complete or incomplete), or NULL. */
Type *struct_tag_lookup(const char *tag);

/* Tag lookup and registration for sema_enum.c. A tag of another kind is
 * reported and flagged in *mismatch. */
Type *struct_tag_find(const char *tag, TagKind kind, SourceLoc loc,
                      int current_scope_only, int *mismatch);
void struct_tag_register(char *tag, Type *ty, TagKind kind, SourceLoc loc);

/* Tags declared in the innermost scope, and binding them again. */
ScopeTag *struct_tag_scope_tags(void);
void struct_tag_rebind(const ScopeTag *list);

#endif /* XCC_SEMA_STRUCT_H */
