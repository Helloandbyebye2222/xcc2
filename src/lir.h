/* SPDX-License-Identifier: MIT */
#ifndef XCC_LIR_H
#define XCC_LIR_H

#include <stdio.h>
#include "ast.h"
#include "target.h"

typedef enum {
    LIR_MOVI,
    LIR_MOV,
    LIR_LOAD,
    LIR_STORE,
    LIR_LEA,
    LIR_LEA_SYM,
    LIR_ADD,
    LIR_SUB,
    LIR_MUL,
    LIR_DIV,
    LIR_MOD,
    LIR_SDIV_POW2, /* signed trunc-toward-zero / 2^aux */
    LIR_SMOD_POW2, /* signed trunc-toward-zero % 2^aux */
    LIR_UDIV_POW2, /* unsigned / 2^aux */
    LIR_UMOD_POW2, /* unsigned % 2^aux */
    LIR_AND,
    LIR_XOR,
    LIR_OR,
    LIR_SHL,
    LIR_SHR,
    LIR_SAR,
    LIR_NEG,
    LIR_SETCC,
    LIR_FMOVI,
    LIR_FADD,
    LIR_FSUB,
    LIR_FMUL,
    LIR_FDIV,
    LIR_FNEG,
    LIR_FSETCC,
    LIR_FRET,       /* load an F80 return value into x87 ST(0) */
    LIR_BR,
    LIR_JMP,
    LIR_LABEL,
    LIR_CONV,
    LIR_CALL,
    LIR_RET,
    LIR_MEMCPY,   /* a=dst addr, b=src addr, aux=size bytes */
} LirOp;

typedef enum {
    OPND_NONE,
    OPND_VREG,
    OPND_PHYS,
    OPND_IMM,
    OPND_MEM,
} OpndKind;

typedef enum { LIR_W4, LIR_W8 } LirWidth;

typedef enum { LIR_SGN_Z, LIR_SGN_S, LIR_SGN_U } LirSign;

typedef enum { LIR_FP_NONE, LIR_FP_F32, LIR_FP_F64, LIR_FP_F80 } LirFloatWidth;

typedef enum {
    LIR_TYPE_I64,
    LIR_TYPE_I32,
    LIR_TYPE_F32,
    LIR_TYPE_F64,
    LIR_TYPE_F80,
} LirType;

typedef enum {
    CC_EQ,
    CC_NE,
    CC_LT,
    CC_LE,
    CC_GT,
    CC_GE,
} LirCond;

typedef enum {
    CONV_ZEXT8,
    CONV_SEXT8,
    CONV_ZEXT16,
    CONV_SEXT16,
    CONV_ZEXT32,     /* zero-extend low 32 bits to 64 (unsigned widen) */
    CONV_SEXT32_64,
    CONV_TRUNC_LO32,
    CONV_SI32_F32,
    CONV_SI32_F64,
    CONV_SI64_F32,
    CONV_SI64_F64,
    CONV_UI32_F32,
    CONV_UI32_F64,
    CONV_UI64_F32,
    CONV_UI64_F64,
    CONV_F32_SI32,
    CONV_F32_SI64,
    CONV_F64_SI32,
    CONV_F64_SI64,
    CONV_F32_UI32,
    CONV_F64_UI32,
    CONV_F32_UI64,
    CONV_F64_UI64,
    CONV_F32_F64,
    CONV_F64_F32,
    CONV_F32_F80,
    CONV_F64_F80,
    CONV_F80_F32,
    CONV_F80_F64,
    CONV_SI32_F80,
    CONV_SI64_F80,
    CONV_UI32_F80,
    CONV_UI64_F80,
    CONV_F80_SI32,
    CONV_F80_SI64,
    CONV_F80_UI32,
    CONV_F80_UI64,
} ConvKind;

#define LIR_NO_VREG (-1)
#define LIR_FP      (-1)
#define LIR_NO_IDX  (-1)

typedef struct Operand Operand;
struct Operand {
    OpndKind kind;
    union {
        int vreg;
        int phys;
        long imm;
        struct {
            int base;
            long disp;
            int index;
            int scale;
        } mem;
    } u;
};

typedef struct Instr Instr;
struct Instr {
    LirOp op;
    int dst;
    Operand a;
    Operand b;
    LirWidth w;
    LirSign sgn;
    LirFloatWidth fpw;
    LirCond cc;
    ConvKind conv;
    long double fimm; /* FMOVI host representation; F80 uses 10 payload bytes */
    int label;
    char *call_name;
    int call_indirect;
    int call_reg;
    unsigned call_effects; /* CALL_EFFECT_* flags from the source call */
    char *sym_name;
    int nargs;
    int call_nreg;
    int call_ngpr;
    int call_nsse;
    Operand *call_args;
    LirType *call_arg_types;
    /* Optional, indexed like call_args.  A nonzero entry for a stack argument
     * forces it to start on a 16-byte boundary of the outgoing area: the first
     * chunk of a record whose alignment is 16 (psABI 3.2.3).  NULL means no
     * such arguments.  Only lir.c and lower.c read or write it. */
    const unsigned char *call_arg_align16;
    LirType call_ret_type;
    int aux; /* LOAD/STORE: byte width; POW2 ops: log2(divisor) */
    int is_volatile; /* observable LOAD/STORE/MEMCPY access */
    int position; /* allocator order, assigned after phi elimination */
};

typedef int LirBlockId;

#define LIR_NO_BLOCK (-1)

typedef struct {
    LirBlockId pred;
    int value;
} PhiInput;

typedef struct {
    int dst;
    PhiInput *inputs;
    int ninputs;
    int cap;
} LirPhi;

typedef enum {
    LIR_TERM_NONE,
    LIR_TERM_JMP,
    LIR_TERM_BR,
    LIR_TERM_RET,
    LIR_TERM_UNREACHABLE,
} LirTermKind;

typedef struct {
    LirTermKind kind;
    int position;
    LirBlockId target;
    LirBlockId true_target;
    LirBlockId false_target;
    Operand a;
    Operand b;
    LirWidth w;
    LirSign sgn;
    LirFloatWidth fpw;
    LirCond cc;
} LirTerminator;

typedef struct {
    LirBlockId id;
    int start_position;
    int end_position;
    Instr *instrs;
    int ninstr;
    int cap;
    LirPhi *phis;
    int nphis;
    int phis_cap;
    LirTerminator term;
    LirBlockId *preds;
    int npreds;
    int preds_cap;
} LirBlock;

typedef enum {
    LIR_STAGE_SSA,
    LIR_STAGE_LOWERED,
} LirStage;

typedef struct {
    int offset;
    int vreg;
} LocalHome;

typedef struct LirFn LirFn;
struct LirFn {
    char *name;
    LirStage stage;
    LirBlock *blocks;
    int nblocks;
    int blocks_cap;
    LirBlockId entry_block;
    LirBlockId *label_blocks;
    int label_blocks_cap;
    int npositions;

    /* Linear backend form, populated by lir_cfg_lower(). */
    Instr *instrs;
    int ninstr;
    int cap;
    int nvreg;
    int *vreg_fixed_phys;
    LirType *vreg_type;
    int vreg_fixed_cap;
    int label_count;
    int epilogue_label;
    FrameLocal *frame_locals;
    int nframe_locals;
    LocalHome *homes;
    int nhomes;
    int homes_cap;
};

Operand lir_vreg(int v);
Operand lir_phys(int r);
Operand lir_imm(long imm);
Operand lir_mem(int base, long disp);
Operand lir_mem_idx(int base, int index, int scale, long disp);
Operand lir_none(void);
int lir_instruction_defines_vreg(const Instr *ins);

LirFn *lir_fn_new(const char *name);
int lir_new_vreg(LirFn *fn);
int lir_new_vreg_class(LirFn *fn, RegClass reg_class);
int lir_new_vreg_type(LirFn *fn, LirType type);
LirType lir_vreg_type(const LirFn *fn, int vreg);
RegClass lir_vreg_class(const LirFn *fn, int vreg);
int lir_type_storage_size(LirType type);
int lir_type_storage_align(LirType type);
void lir_precolor_vreg(LirFn *fn, int vreg, int phys);
int lir_vreg_precolor(const LirFn *fn, int vreg);
int lir_new_label(LirFn *fn);
LirBlockId lir_new_block(LirFn *fn);
LirBlockId lir_label_block(LirFn *fn, int label);
LirBlock *lir_get_block(LirFn *fn, LirBlockId id);
int lir_block_emit(LirBlock *block, Instr ins);
LirPhi *lir_block_add_phi(LirBlock *block, int dst);
void lir_phi_add_input(LirPhi *phi, LirBlockId pred, int value);
int lir_emit(LirFn *fn, Instr ins);
void lir_dump_fn(LirFn *fn, FILE *out);
int lir_home_vreg(const LirFn *lf, int offset);
int lir_is_home_vreg(const LirFn *lf, int vreg);
void lir_bind_home(LirFn *lf, int offset, int vreg);
int lir_max_outgoing(const LirFn *lf);
int lir_call_stack_offset(const Instr *ins, int index);
int lir_call_stack_size(const Instr *ins);
int lir_call_outgoing_size(const Instr *ins);

#endif /* XCC_LIR_H */
