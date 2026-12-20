# Global state audit

Inventory of file-scope and function-local `static` data in the compiler, made
before any state moves into a context object (track C, phase C0). Taken from
`nm -C build/*.o build/cpp/*.o`, keeping data (`b`, `B`, `d`, `D`) symbols, then
reading each one. Re-run it before every C phase:

    for o in build/*.o build/cpp/*.o; do nm -C $o | awk -v f=$o '$2 ~ /^[bBdD]$/ {print f": "$3" "$4}'; done

Each row is state that survives from one call to the next. `Phase` is the
commit that moves it into the context (`XccCtx`).

## Mutable state to move

| Object | Symbols | What it holds | Phase |
| --- | --- | --- | --- |
| `arena.o` | `head` | process-wide arena block list, freed by `arena_free_all` | C1 |
| `diag.o` | `diag_error_count`, `diag_warning_count`, `nest_depth`, `nest_reported` | error and warning counts, depth guard | C1 |
| `diag.o` | `warn_opts`, `warn_error_global`, `colors_inited` | `-W` configuration and colour detection (options, set once by the driver) | C1 |
| `abi_sysv_amd64.o` | `abi_compat_mode` | `-fabi-compat=` option | C1 |
| `sema_scope.o` | `scopes`, `locals`, `local_index`, `offset_index*`, `frame_locals`, `cur_offset`, `tables_ready` | block scopes and locals of the current function | C2 |
| `sema_typedef.o` | `entries`, `name_index`, `scope_starts`, `cur_depth`, `tables_ready` | typedef names and their scopes | C2 |
| `sema_struct.o` | `tags`, `tag_index`, `scopes`, `tables_ready` | struct and union tags | C2 |
| `sema_enum.o` | `tags`, `tag_index`, `consts`, `const_index`, `tables_ready` | enum tags and constants | C2 |
| `sema_functab.o` | `funcs`, `func_index`, `tables_ready` | file-scope functions and objects | C2 |
| `sema.o` | `cur_fn`, `cur_fname`, `cur_ret_ty`, `current_switch`, `function_labels`, `loop_depth`, `block_static_objects`, `block_static_tail`, `next_block_static_id` | "current function" state during semantic analysis | C2 |
| `ast.o` | `g_typedef_decls`, `literal_head`, `literal_tail`, `next_literal_id` | typedef declarations seen, string literal list and ids | C3 |
| `ast_const_prop.o` | `binds`, `saved`, `pools_ready`, `scope_start` | const-prop bindings and snapshots | C3 |
| `lexer.o` | `lexer_cpp` | the active preprocessor | C3 |
| `parser.o` | `g_program`, `local_declspec`, `yychar`, `yylval`, `yylloc`, `yynerrs` | parse result, parser and Bison state (Bison is not `api.pure` yet) | C3 |
| `main.o` | `path.0` | static buffer in `resource_include_dir` (driver only) | C4 |

## Read-only data (no change needed)

- `type.o`: `ty_void` ... `ty_long_double`. Statically initialized scalar types.
  Types are never interned or cached: `type_ptr`, `type_array`, `type_func`,
  `type_qualify` and the struct constructors allocate a fresh `Type` from the
  arena, and nothing writes to a `ty_*` singleton, so two contexts can share
  them and the "per-context type cache" risk in the plan does not apply. Keep
  them effectively const: any later code that writes to one needs a context.
- `emit_x86.o`: `X86_SYSV`, `names.*`, `xmm_names.*`. Register names and the
  target description. The plan's four `emit_x86.c` statics are all of this
  kind; nothing there is mutable.
- `lexer.o` (`puncts`, `words`), `cpp/macro.o` (`months`,
  `punctuator_spellings`), `cpp/cpp.o` (`pragma_specs`), `parser.o`
  (`yytname`), `diag.o` (`sgr_*`): lookup tables.

## No file-scope or static data

`lower.c`, `regalloc.c`, `liveness.c`, `ivset.c`, `intconst.c`, `source.c`,
`pool.c`, `symtab.c`, every `lir*.c` and `codegen.c`, `ast_opt.c`,
`ast_const_fold.c`, `cpp/expr.c` and `cpp/include.c` have no data symbols, so
the plan's concern about hidden statics in `lower.c`, `regalloc.c` and
`emit_x86.c` is resolved: there are none. `cpp/cpp.c` and `cpp/macro.c` hold
only the read-only tables above; `cpp_create` builds a real object.

## Libc calls that are not thread-safe

Found by grep; relevant to phase C5, not to the context work:

- `cpp/macro.c`: `gmtime` / `localtime` (shared static result). Use
  `gmtime_r` / `localtime_r`.
- `main.c`, `cpp/cpp.c`, `cpp/include.c`: `strerror` (may use a static buffer).
  Use `strerror_r` or format `errno` explicitly in library paths.
- `getenv` (`diag.c`, `main.c`, `cpp/macro.c`) is safe while nothing calls
  `setenv`.

## Bugs found by the audit

- Const-prop's pools came from the arena but `pools_ready` was never reset, so
  the second translation unit in one process used freed memory. Fixed with
  `ast_const_prop_reset()`; `tests/run-multi-tu.sh` covers it.

## Checks added in C0

- `tests/run-multi-tu.sh`: every valid acceptance case compiled alone and then
  all of them in one process (sorted, reversed, three shuffles), asm
  byte-identical. Part of `make test` and `make sanitize`.
- `make tsan`: ThreadSanitizer build running `lir-tests`, `tests/run.sh` and
  the multi-TU test. Clean today; phase C5 adds threaded runs.
