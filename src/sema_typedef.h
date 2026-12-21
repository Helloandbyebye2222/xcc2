/* SPDX-License-Identifier: MIT */
#ifndef XCC_SEMA_TYPEDEF_H
#define XCC_SEMA_TYPEDEF_H

#include "ast.h"

/* The ordinary identifier namespace (C89 3.1.2.3) as the parser sees it: file
 * scope + nested block scopes. Each name is a typedef, an enumeration constant
 * or some other identifier that hides an outer one. */

void typedef_reset(void);

void typedef_enter_scope(void);
void typedef_leave_scope(void);

/* Bind `name` as synonym for `ty` in the current scope. Errors on redefinition. */
void typedef_bind(char *name, Type *ty, SourceLoc loc);

/* Record an ordinary identifier that hides an outer typedef name. */
void typedef_hide_name(char *name, SourceLoc loc);

/* Bind an enumeration constant in the current scope. */
void typedef_bind_enum_const(char *name, long value, SourceLoc loc);

/* Nonzero if `name` currently means an enumeration constant. */
int typedef_enum_const(const char *name, long *out_value);

/* Copy of the constants declared in the innermost scope. */
Enumerator *typedef_scope_constants(void);

/* Resolve a typedef name to its Type *, or NULL if not a typedef. */
Type *typedef_lookup(const char *name);

/* Resolve TY_TYPEDEF_REF specifier to concrete Type * (or fallback on error). */
Type *typedef_resolve_spec(Type *spec, SourceLoc loc);

/* Recursively resolve typedef refs inside pointers and arrays. */
Type *typedef_resolve_type(Type *ty, SourceLoc loc);

int typedef_declared_here(const char *name);
int typedef_lookup_loc_here(const char *name, SourceLoc *out_loc);

/* Apply declarator to base and bind each typedef name (comma lists later). */
void typedef_declare(Type *base, Declarator *decl, SourceLoc loc);

#endif /* XCC_SEMA_TYPEDEF_H */
