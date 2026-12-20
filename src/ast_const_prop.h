/* SPDX-License-Identifier: MIT */
#ifndef XCC_AST_CONST_PROP_H
#define XCC_AST_CONST_PROP_H

#include "ast.h"

/* Propagate known integer locals through fn's body. Returns 1 if changed. */
int ast_const_prop_function(Function *fn);

/* Forget the binding pools. They live in the arena, which is released at the
 * end of each translation unit, so they must be rebuilt for the next one. */
void ast_const_prop_reset(void);

#endif /* XCC_AST_CONST_PROP_H */
