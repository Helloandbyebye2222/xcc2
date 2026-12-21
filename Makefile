# SPDX-License-Identifier: MIT
CC      ?= cc
CFLAGS  ?= -std=c11 -Wall -Wextra -g
CPPFLAGS = -Isrc -Ibuild
BISON   ?= bison

BUILD = build
BIN   = xcc

# Hand-written sources
SRCS = src/main.c src/arena.c src/ctx.c src/source.c src/cpp/cpp.c src/cpp/macro.c \
       src/cpp/expr.c src/cpp/include.c src/lexer.c \
       src/ast.c src/type.c src/diag.c src/sema.c \
       src/sema_scope.c src/sema_functab.c src/sema_typedef.c src/sema_struct.c \
       src/sema_enum.c src/abi_sysv_amd64.c src/pool.c src/symtab.c src/ivset.c \
       src/intconst.c src/ast_const_fold.c src/ast_const_prop.c src/ast_opt.c \
       src/lir_opt.c src/lir_dom.c src/lir_mem2reg.c src/lir_copy_prop.c \
       src/lir_dce.c src/lir_licm.c \
       src/lir_algebraic_simplify.c src/lir_strength_reduce.c \
       src/codegen.c \
       src/lir.c src/lir_cfg.c src/lower.c src/liveness.c src/regalloc.c src/emit_x86.c
OBJS = $(patsubst src/%.c,$(BUILD)/%.o,$(SRCS))

# Generated parser source is compiled with warnings off
GEN_OBJS = $(BUILD)/parser.o

DEPS = $(OBJS:.o=.d) $(GEN_OBJS:.o=.d)

.PHONY: all clean test examples stress sanitize

LIR_TEST_SRCS = tests/lir/main.c tests/lir/test.c \
                tests/lir/algebraic.c tests/lir/strength_reduce.c \
                tests/lir/dce.c \
                tests/lir/licm.c tests/lir/mem2reg.c tests/lir/copy_prop.c \
                tests/lir/cfg.c tests/lir/regalloc.c \
                tests/lir/x87.c tests/lir/symtab.c tests/lir/ivset.c
LIR_TEST_OBJS = $(BUILD)/arena.o $(BUILD)/ctx.o $(BUILD)/source.o $(BUILD)/diag.o $(BUILD)/lir.o \
                $(BUILD)/lir_cfg.o $(BUILD)/lir_dom.o $(BUILD)/lir_mem2reg.o \
                $(BUILD)/lir_copy_prop.o $(BUILD)/lir_dce.o $(BUILD)/lir_licm.o \
                $(BUILD)/lir_algebraic_simplify.o $(BUILD)/lir_strength_reduce.o \
                $(BUILD)/type.o $(BUILD)/pool.o $(BUILD)/symtab.o $(BUILD)/ivset.o \
                $(BUILD)/abi_sysv_amd64.o $(BUILD)/liveness.o \
                $(BUILD)/regalloc.o $(BUILD)/emit_x86.o

all: $(BIN)

$(BIN): $(OBJS) $(GEN_OBJS)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD):
	mkdir -p $(BUILD)

# bison generates parser.c and parser.h together; grouped targets prevent
# parallel make from running the same recipe once for each output.
$(BUILD)/parser.c $(BUILD)/parser.h &: src/parser.y | $(BUILD)
	$(BISON) -d -o $(BUILD)/parser.c src/parser.y

# hand-written objects (with full warnings + auto deps)
$(BUILD)/%.o: src/%.c | $(BUILD)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/lexer.o: $(BUILD)/parser.h

# generated object (warnings suppressed; bison output is noisy).
GEN_CPPFLAGS = $(CPPFLAGS)

$(BUILD)/parser.o: $(BUILD)/parser.c | $(BUILD)
	$(CC) $(CFLAGS) $(GEN_CPPFLAGS) -w -MMD -MP -c $< -o $@

$(BUILD)/lir-tests: $(LIR_TEST_SRCS) $(LIR_TEST_OBJS)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LIR_TEST_SRCS) $(LIR_TEST_OBJS) -o $@

# ABI classifier unit test (links only the ABI module, types and arena).
$(BUILD)/abi-classify-test: tests/abi/classify_test.c $(BUILD)/abi_sysv_amd64.o \
                            $(BUILD)/type.o $(BUILD)/arena.o $(BUILD)/ctx.o $(BUILD)/diag.o \
                            $(BUILD)/source.o
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@

# Context unit tests (links the context, arena and diagnostics modules).
$(BUILD)/ctx-test: tests/ctx/ctx_test.c $(BUILD)/abi_sysv_amd64.o $(BUILD)/type.o \
                   $(BUILD)/arena.o $(BUILD)/ctx.o $(BUILD)/diag.o \
                   $(BUILD)/source.o $(BUILD)/cpp/cpp.o $(BUILD)/cpp/macro.o \
                   $(BUILD)/cpp/expr.o $(BUILD)/cpp/include.o \
                   $(BUILD)/sema_scope.o $(BUILD)/sema_typedef.o \
                   $(BUILD)/sema_struct.o $(BUILD)/sema_functab.o $(BUILD)/pool.o $(BUILD)/symtab.o \
                   $(BUILD)/ast.o $(BUILD)/intconst.o
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@

test: $(BIN) $(BUILD)/lir-tests $(BUILD)/abi-classify-test $(BUILD)/ctx-test
	./$(BUILD)/lir-tests
	./$(BUILD)/abi-classify-test
	./$(BUILD)/ctx-test
	./tests/run.sh
	./tests/run-cpp.sh
	./tests/run-cpp-driver.sh
	./tests/run-layout.sh
	./tests/run-multi-tu.sh

examples: $(BIN)
	./examples/build.sh

# Stress inputs for the table-limit work (see tests/stress/run-stress.sh).
stress: $(BIN)
	./tests/stress/run-stress.sh

# ASan + UBSan build in its own directory, then the full test suite and the
# stress set against it. Leak detection is off for the compiler runs: the
# driver never frees its arena before exit, so LeakSanitizer would flag every
# run. The context test frees what it creates, so it runs with leaks on.
SAN_FLAGS = -std=c11 -Wall -Wextra -g -O1 -fno-omit-frame-pointer \
            -fsanitize=address,undefined -fno-sanitize-recover=undefined
sanitize:
	$(MAKE) BUILD=build-san BIN=xcc-san CFLAGS="$(SAN_FLAGS)" xcc-san build-san/lir-tests build-san/ctx-test
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./build-san/lir-tests
	ASAN_OPTIONS=detect_leaks=1 ./build-san/ctx-test
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./tests/run.sh
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./tests/run-cpp.sh
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./tests/run-cpp-driver.sh
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./tests/run-layout.sh
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san ./tests/run-multi-tu.sh
	ASAN_OPTIONS=detect_leaks=0 XCC=./xcc-san XCC_STRESS_VMEM_KB=unlimited ./tests/stress/run-stress.sh

# ThreadSanitizer build in its own directory. The compiler is single-threaded
# until track C lands, so this is a baseline: it must stay clean now, and the
# concurrency tests of phase C5 run through it. Needs a TSan runtime (libtsan).
TSAN_FLAGS = -std=c11 -Wall -Wextra -g -O1 -fno-omit-frame-pointer \
             -fsanitize=thread
tsan:
	$(MAKE) BUILD=build-tsan BIN=xcc-tsan CFLAGS="$(TSAN_FLAGS)" xcc-tsan build-tsan/lir-tests
	XCC=./xcc-tsan ./build-tsan/lir-tests
	XCC=./xcc-tsan ./tests/run.sh
	XCC=./xcc-tsan ./tests/run-multi-tu.sh

clean:
	rm -rf $(BUILD) build-san build-tsan $(BIN) xcc-san xcc-tsan

-include $(DEPS)
