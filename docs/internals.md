# Compiler internals

## Pipeline

```
 C source ──▶ preprocessing-token scanner ──▶ C-token adapter
                                                    │
                                                    ▼
                                            parser (bison) ──▶ AST
                                                   │
                          arena-allocated, thin    │
                          grammar actions only     ▼
                                            sema (types, lvalues,
                                                  function table)
                                                   │
                                                   ▼
                                      lower ──▶ CFG LIR
                                                   │
                                                   ▼
                                  mem2reg / SSA optimizations
                                  (constant folding, DCE, LICM,
                                   algebraic and strength reduction)
                                                   │
                                                   ▼
                                      liveness ──▶ regalloc
                                                   (range-aware weighted
                                                    linear scan)
                                                   │
                                                   ▼
                                      emit_x86 ──▶ x86-64 .s ──▶ gcc ──▶ binary
```

## Stages

The preprocessor works on preprocessing tokens, which an adapter converts to C
tokens for the Bison parser.

The parser builds AST nodes and attaches parsed types to declarations. **sema**
owns type checking. **lower** builds CFG-based LIR with virtual registers;
mem2reg promotes eligible locals into SSA form before CFG optimizations run.
**liveness** builds segmented live ranges, use/definition positions, and
loop-weighted spill costs. The range-aware linear-scan allocator reuses
registers across lifetime holes and assigns registers or spill slots; the
**emit_x86** prints AT&T assembly. Scalar locals and parameters that are not
address-taken may live in registers across loops; arrays and address-taken
locals stay on the stack.

## Debugging

Debug flags: `--xcc-dump-raw-lir` (unoptimized SSA LIR), `--xcc-dump-lir`
(optimized, phi-lowered LIR), `--xcc-dump-lir-alloc` (liveness, assigned
locations, and spill/frame metrics),
`--xcc-verify-lir`, and `--xcc-no-verify-lir`.
