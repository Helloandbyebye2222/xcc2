/* SPDX-License-Identifier: MIT */
#ifndef XCC_ABI_SYSV_AMD64_H
#define XCC_ABI_SYSV_AMD64_H

#include "type.h"

/* SysV AMD64 record passing: per-eightbyte INTEGER/SSE classification. */

typedef enum {
    ABI_ARG_GPR,       /* 1–8 bytes in one GPR                         */
    ABI_ARG_GPR_PAIR,  /* 9–16 bytes in two GPRs                       */
    ABI_ARG_STACK,     /* MEMORY class: copied to the caller's stack arg area */
} AbiArgKind;

typedef enum {
    ABI_RET_GPR,       /* 1–8 bytes in RAX                             */
    ABI_RET_GPR_PAIR,  /* 9–16 bytes in RAX + RDX                      */
    ABI_RET_SRET,      /* >16 bytes via hidden pointer in RDI          */
    ABI_RET_X87,       /* record that is exactly one long double: %st0 */
} AbiRetKind;

typedef struct {
    AbiArgKind kind;
    int size;
    int ngpr;          /* GPR slots consumed (1 or 2; 0 for STACK)     */
} AbiArgPlan;

typedef struct {
    AbiRetKind kind;
    int size;
} AbiRetPlan;

/* Per-eightbyte classification of a struct/union (psABI 3.2.3).  Replaces
 * the size-only plans above as callers migrate. */
typedef enum {
    ABI_CLASS_NONE,    /* padding only; merges as SSE-compatible          */
    ABI_CLASS_INTEGER,
    ABI_CLASS_SSE,
    ABI_CLASS_MEMORY
} AbiClass;

typedef struct {
    int size;
    int memory;        /* 1: stack argument / sret return                  */
    int neb;           /* eightbytes in registers: 1 or 2 (0 when memory)  */
    AbiClass cls[2];   /* INTEGER or SSE for each register eightbyte       */
    int bytes[2];      /* valid bytes in each eightbyte (1..8)             */
    int ngpr, nsse;    /* registers consumed                               */
} AbiRecordPlan;

/* ABI compatibility mode (-fabi-compat=).  The default follows the current
 * psABI.  ABI_COMPAT_GCC_4_3 is reserved for the pre-4.4 GCC treatment of
 * unions that mix long double with a non-x87 member; the mode is parsed and
 * stored here, and only abi_classify_record may consult it. */
typedef enum {
    ABI_COMPAT_CURRENT,
    ABI_COMPAT_GCC_4_3
} AbiCompat;

/* Returns 1 and sets *out for "current" or "gcc-4.3"; 0 for anything else. */
int abi_compat_parse(const char *name, AbiCompat *out);
void abi_compat_set(AbiCompat mode);
AbiCompat abi_compat_get(void);

int abi_type_is_record_pass(Type *ty);
void abi_classify_record(Type *ty, AbiRecordPlan *out);
int abi_record_fits(const AbiRecordPlan *plan, int gpr_used, int sse_used);
void abi_arg_plan(Type *ty, AbiArgPlan *out);
void abi_ret_plan(Type *ty, AbiRetPlan *out);
int abi_stack_arg_bytes(int size);
/* Alignment of a stack-passed argument: 16 when the type needs it (long
 * double and records containing one), else 8.  Every stack-layout site
 * (sema params, call lowering, va_arg) must use this one rule. */
int abi_stack_arg_align(Type *ty);
int abi_arg_fits_gprs(const AbiArgPlan *plan, int used, int available);

#endif /* XCC_ABI_SYSV_AMD64_H */
