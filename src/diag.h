/* SPDX-License-Identifier: MIT */
#ifndef XCC_DIAG_H
#define XCC_DIAG_H

#include "token.h"
#include <stdio.h>

/* All diagnostics go to the current context's diagnostic stream, stderr by
 * default (stdout is reserved for the .s output). Errors increment the
 * error count and make xcc exit nonzero. Warnings increment the warning count
 * but do not affect the exit code unless promoted via -Werror. Notes never
 * increment either count. Counts and -W settings belong to the current
 * context (ctx.h). */
int diag_errors(void);
int diag_warnings(void);

typedef enum {
    W_IMPLICIT_FUNCTION_DECLARATION,
    W_CALL_WITHOUT_PROTOTYPE,
    W_CHAR_CONSTANT_OVERFLOW,
    W_CHAR_VALUE_NARROWING,
    W_RETURN_TYPE,
    W_OLD_STYLE_DEFINITION,
    W_IMPLICIT_VOID_POINTER,
    W_SELF_REFERENTIAL_INITIALIZER,
    W_PRAGMAS,
    W_ABI_COMPAT,
    W_LARGE_STRUCT,
    W_COUNT
} DiagWarnId;

void diag_error_at(SourceLoc loc, const char *fmt, ...);
void diag_warning_at(SourceLoc loc, const char *fmt, ...);
void diag_note_at(SourceLoc loc, const char *fmt, ...);

/* Gated warning: respects per-warning enable / -Werror state. */
void diag_warn(DiagWarnId id, SourceLoc loc, const char *fmt, ...);

int diag_warn_enabled(DiagWarnId id);
int diag_warn_as_error(DiagWarnId id);
int diag_warn_default_enabled(DiagWarnId id);
int diag_warn_in_wall_group(DiagWarnId id);
const char *diag_warn_name(DiagWarnId id);
void diag_set_warn_enabled(DiagWarnId id, int enabled);
void diag_set_warn_as_error(DiagWarnId id, int as_error);
void diag_set_warn_error_suppress(DiagWarnId id, int suppress);

/* CLI: 0 = handled, 1 = unknown warning name, 2 = malformed flag. */
int diag_apply_warn_flag(const char *arg);
void diag_disable_all_warnings(void);
void diag_enable_wall_warnings(void);
void diag_print_warnings_help(FILE *f);

/* Driver / fatal messages without a source location (no caret). */
void diag_error(const char *fmt, ...);

/* Recursion depth guard. Every recursive entry point of sema, lowering and
 * const-prop brackets its body with diag_nest_enter()/diag_nest_leave().
 * diag_nest_enter() returns 0 (and the caller must return without recursing
 * or calling diag_nest_leave()) once XCC_MAX_NEST_DEPTH levels are live. The
 * first overflow in a translation unit reports "nesting too deep". */
#define XCC_MAX_NEST_DEPTH 1000
int diag_nest_enter(SourceLoc loc);
void diag_nest_leave(void);
void diag_nest_reset(void);
void diag_fatal(const char *fmt, ...);

#endif /* XCC_DIAG_H */
