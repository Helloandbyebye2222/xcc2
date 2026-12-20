# xcc

A C89 compiler written from scratch, targeting x86-64 (System V ABI, Linux).
It emits AT&T-syntax assembly and, in driver mode, hands assembling/linking off
to `${CC:-cc}`.

xcc can compile and link one or more translation units directly. Use `-S` for
assembly output, `-c` for object output, and `-E` for normalized, marker-free
preprocessed C.

## Quickstart

```sh
echo 'int main(void){ return 2*(3+4)-1; }' | ./xcc -S | gcc -xassembler - -o a && ./a
echo $?   # -> 13
```
Or this more modern version that does not use the two stage idiom.

```sh
echo 'int main(void){ return 2*(3+4)-1; }' | ./xcc -o a && ./a
echo $? # -> 13
```

Or against files:

```sh
./xcc main.c helper.c -o program
./program

./xcc -S program.c -o program.s
```

## Examples

See [`examples/`](examples/) for small programs (prime sieve count, Fibonacci,
GCD, pointer swap). Build and run them all:

```sh
make
./examples/build.sh
```

## Status

The pipeline runs end to end (preprocessing tokens → lex → parse → sema → lower → liveness →
regalloc → emit → `.s` → gcc) with a typed semantic layer and an extensive
acceptance test suite.

| Supported | Not yet |
| --- | --- |
| `char`, `short`, `int`, `long`, `float`, `double`, `void`, pointers (`*`, `&`, dereference) | |
| object/function-like `#define`, `#undef`, rescanning, `#`, `##`, conditionals, and `#line` | |
| `#error` diagnostics | |
| `#pragma once`, `#pragma message`; unknown pragmas ignored | |
| marker-free preprocessing-only output with `-E` | |
| C89 predefined macros, `__XCC__`, and command-line `-D`/`-U` | |
| experimental `#include` with quoted/angle operands and `-I` search paths | |
| C89 implementation headers (use `-Iinclude`): `<stddef.h>`, `<limits.h>`, `<float.h>`, `<errno.h>`, `<string.h>`, `<stdlib.h>` | |
| signed and unsigned integer types, promotions and usual arithmetic conversions | |
| parenthesized declarators (`int (*p)[3]`), casts (`(int (*)[3])`) | |
| N-dimensional arrays, `[]` subscript, `ptr ± int/long`, `ptr - ptr`, param decay | |
| typed declarations, parameters, returns | |
| **function pointers** (arrays, nested declarators, typedefs, casts, brace initialization, indirect calls and returns) | |
| **brace initializers** for scalar arrays, structs, and unions (partial init zero-fills) | |
| unsized `T a[] = {…}` / `T a[][N] = {…}` bound inference (flat or nested) | |
| scalar brace init `int x = {3};`, `int *p = {0};` | |
| **arrays of pointers** (`int *p[3]`) with brace init (`{0}`, `{&a, …}`) | |
| file-scope aggregate initialization (byte images, padding, and bit-fields) | |
| string initialization of local/file-scope `char[]` and `wchar_t[]` objects | |
| file-scope pointer constants (`&object`, member addresses, string literals and addends) | |
| casts `(type)expr`, `(void)expr` discard | |
| `sizeof expr`, `sizeof(type)` (compile-time fold, `unsigned long`) | |
| ordinary and wide character constants (escapes, UTF-8 source characters, and ordinary multi-character packing) | |
| ordinary and wide string literals (escapes, embedded NUL, and same- or mixed-width concatenation) | |
| decimal `float`/`double`/`long double` literals; scalar floating arithmetic, comparisons, casts, storage, static initialization, and SysV calls/returns | |
| function calls (prototyped arg checking, void `*` conversions) | |
| `if` / `else`, `while`, `do ... while`, `for`, blocks and null statements | |
| `switch` / `case` / `default`, fallthrough, `break`, `continue` | |
| function-scoped labels and `goto` (forward and backward) | |
| prefix/postfix `++` and `--` on integer and pointer lvalues | |
| arithmetic, bitwise, shifts, comparisons, unary `+`/`-`/`~`, compound assignments, `&&`, `\|\|`, `!`, `?:`, comma | |
| variadic functions and multiple declarators in one declaration | |
| pointer `==` / `!=` / ordering, truthiness, `p == 0` | |
| `U`/`u` and `L`/`l` integer suffixes (including `UL`/`LU`); `0x` hex literals (C89 typing) | |
| `const` qualification, including pointer levels and assignment constraints | |
| `int`/`long` promotions; `ptr - ptr` → `long` | |
| warnings (`implicit` decl, unprototyped calls, `char` overflow, …) | |
| `-W` / `-Wno-` / `-Wall` / `-Werror` CLI flags (`--help-warnings`) | |
| driver mode for multiple translation units, `-S`, `-c`, and final executable linking | |
| `file:line:col` diagnostics, carets, `note:` spans, color (`auto`) | |
| **`typedef`** (scoped names, declarator application) | |
| **`struct`** (tagged or anonymous, forward-decl, layout), **`.` / `->`**, struct assign (`LIR_MEMCPY`), bit-fields (x86-64 System V layout, same sizes and offsets as gcc) | |
| **`union`** (tagged or anonymous, forward-decl, overlap layout), member access, union assign | |
| **`enum`** (tagged/anonymous, enumerator constants, enum variables as `int`) | |
| `struct S *` / `union U *` parameters and returns, struct/union by-value param/return | |
| file- and block-scope `extern`/`static`, block-scope `auto`/`register`, and `register` parameters | |
| compiler headers such as `stdio.h` (see [`include/README.md`](include/README.md)) | GNU `__typeof__` |

`typedef`, `extern`, and `static` are supported at file and block scope.

**Struct/union ABI:** passing and returning structs and unions by value
follows the SysV AMD64 classification per eightbyte: INTEGER eightbytes use
GPRs, `float`/`double` eightbytes use XMM registers, and a record that does not
fit in the remaining registers goes on the stack whole. Records over 16 bytes
use stack arguments and sret returns. A record with a `long double` member is
class X87: it is always passed in memory, 16-byte aligned, and returned through
sret, except a record that is exactly one `long double` (including a union of
`long double` members), which returns in `%st0` like the scalar. Tested in both directions against GCC
(`tests/abi/float_struct_*`). The same classification applies to records in
the variable part of a call and to `va_arg`: a record needs all of its GPR and
XMM slots or it is read from the overflow area whole (`tests/abi/float_vararg_*`).
`-fabi-compat=current` (default) follows the current psABI;
`-fabi-compat=gcc-4.3` is accepted and reserved for the pre-4.4 GCC union
quirk, with the `abi-compat` warning to report where it applies.
Not implemented: the `gcc-4.3` mode has no effect yet.

### setjmp / longjmp

Hosted non-local control flow via `<setjmp.h>` (`-Iinclude`) is supported on
x86-64 Linux by linking against glibc. `jmp_buf` uses the glibc-compatible
layout, while the public macros expand to xcc builtins.

The builtins validate their arguments and lower to the glibc `_setjmp` and
`longjmp` symbols with generic call-effect flags:

- `setjmp` is marked `returns-twice`.
- `longjmp` is marked `noreturn`, and its block has no normal CFG successor.

The optimizer and register allocator otherwise use their ordinary call rules.
In accordance with C89, an automatic non-`volatile` local modified after
`setjmp` has an indeterminate value after `longjmp`; use `volatile` when that
value must survive. Volatile and address-taken locals already remain in memory,
so setjmp no longer requires name-based liveness/regalloc exceptions or
whole-function mem2reg disabling. See
[`include/README.md`](include/README.md#setjmp--longjmp).

**Floating point:** scalar `float` and `double` use SSE registers and the SysV
AMD64 calling convention. Scalar `long double` is a 16-byte, 16-aligned,
memory-resident F80 value with x87 arithmetic, comparisons, loads/stores, all
integer/`float`/`double` conversions, 16-byte stack arguments, and `ST(0)`
returns. Mixed-signature calls and returns are tested in both directions
against GCC. `L`-suffixed literals retain x87 precision, and local-static and
file-scope F80 initializers emit deterministic zero padding. An x87
stack-register allocator is a possible later optimization, not a correctness
prerequisite.

> Locals use type-aware stack layout (`char` 1 byte, `int` 4 bytes, `long` and
> pointers 8 bytes). On x86-64 Linux (SysV LP64), `long` is 64 bits — the same
> width as pointers.
>
> Plain `char` loads as an unsigned byte (0–255); use `unsigned char` when you
> need an explicitly unsigned type in expressions. Multi-character constants
> pack up to four decoded bytes from left to right (`'ab' == 0x6162`); this is
> xcc's implementation-defined C89 behavior.
>
> **Literal encoding:** xcc treats source and ordinary string literals as
> UTF-8. Wide literals use the implementation header's 32-bit `wchar_t` and
> encode each UTF-8 source character as one Unicode scalar value. Numeric
> escapes specify one code-unit value directly rather than being UTF-8
> transcoded. If adjacent ordinary and wide string tokens are mixed, the
> ordinary UTF-8 bytes are promoted and the result is a wide string.
>
> `sizeof` is evaluated at compile time in sema (no runtime codegen). Array
> operands do not decay; function, `void`, and incomplete types are rejected.
> The operand of `sizeof expr` is not evaluated.
>
> Eligible integer, `float`, and `double` locals are promoted from stack slots
> into typed SSA values; address-taken and narrow integer objects stay in memory.
> Brace initializers pad unspecified elements with zero (`{0}` zero-fills the
> whole array). Partial lists and excess-element errors follow C89 aggregate rules.
> Init element expressions are lowered normally so `cosfold`/`cosprop` can fold them.
>
> `auto` arrays without an initializer are not zero-initialized (faithful C89).

## How it works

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

The native preprocessing-token input path is active, including C89 trigraphs,
line splicing, comment replacement, object-like macros, `#undef`, replacement
rescanning, and conditional inclusion. Function-like macros, argument prescan,
stringification, token pasting, the C89 predefined macros, `__XCC__`, and
command-line `-D`/`-U` are also implemented. `#line` updates logical diagnostic
locations and file names. Active `#error` directives emit
their unexpanded preprocessing-token messages. Unknown pragmas are ignored,
`#pragma once` suppresses repeated physical-file inclusions, and macro-expanded
`#pragma message` notes report build configuration on stderr. `-E` emits clean,
marker-free preprocessed C without invoking the parser. Includes and other
directives remain a work in progress; quoted and angle-bracket includes with
`-I` search paths are available experimentally. See
[`src/cpp/README.md`](src/cpp/README.md) for the detailed support matrix.
The compiler's `__builtin_*` forms and predefined macros are documented in
[`docs/builtins.md`](docs/builtins.md).

The parser builds AST nodes and attaches parsed types to declarations. **sema**
owns type checking. **lower** builds CFG-based LIR with virtual registers;
mem2reg promotes eligible locals into SSA form before CFG optimizations run.
**liveness** builds segmented live ranges, use/definition positions, and
loop-weighted spill costs. The range-aware linear-scan allocator reuses
registers across lifetime holes and assigns registers or spill slots; the
**emit_x86** prints AT&T assembly. Scalar locals and parameters that are not
address-taken may live in registers across loops; arrays and address-taken
locals stay on the stack.

Debug flags: `--xcc-dump-raw-lir` (unoptimized SSA LIR), `--xcc-dump-lir`
(optimized, phi-lowered LIR), `--xcc-dump-lir-alloc` (liveness, assigned
locations, and spill/frame metrics),
`--xcc-verify-lir`, and `--xcc-no-verify-lir`.

Warning flags: `-W<name>`, `-Wno-<name>`, `-Wall`, `-w`, `-Werror` — see
`--help-warnings` for the catalog. xcc `-Wall` enables warnings that default to
off; it is not gcc `-Wall`.

## Build & test

```sh
make            # requires bison + a C compiler
make test       # compile each tests/cases/*.c, run it, assert the exit code
./examples/build.sh
make clean
```

The generated parser source is produced into `build/` and is not committed.

The [`repos/`](repos/) checks document reproducible builds of selected
third-party C code. The jsmn, uthash, zlib, and Lua scripts fetch pinned
sources, compile them with xcc, link with `${CC:-cc}`, and run their checks.
The full zlib 1.3.1 library includes its `gz*` file API and exercises xcc's
minimal x86-64 Linux POSIX filesystem headers. Their public types and structure
layouts are checked against the glibc ABI. uthash uses its supported
`NO_DECLTYPE` portability mode because xcc intentionally does not yet implement
the GNU `__typeof__` extension. Unmodified Lua 5.5.1 builds and runs in its
portable C89 mode with compiler builtins disabled, including Lua's upstream
internal test instrumentation and portable test suite.

## Roadmap

- optionally optimize memory-resident F80 values with an x87 stack scheduler after
  source-level semantics and ABI interoperability are complete
- function-pointer and nested-declarator conformance edge cases (most we handled)
- stabilize C89 preprocessor support
- add more builtins and GNU extensions
- add more headers
- arm64 support
- compile increasingly substantial C89 programs and libraries

## Documentation

| Document | Covers |
| --- | --- |
| [`docs/builtins.md`](docs/builtins.md) | `__builtin_*` forms and predefined macros |
| [`src/cpp/README.md`](src/cpp/README.md) | preprocessor support matrix and design |
| [`include/README.md`](include/README.md) | implementation headers and the POSIX tier |
| [`examples/README.md`](examples/README.md) | example programs |
| [`repos/README.md`](repos/README.md) | third-party build checks |
| [`AGENTS.md`](AGENTS.md) | contributor and coding-agent guide |

## License

MIT — see [LICENSE](LICENSE). Build-time tool credits in
[THIRD_PARTY.md](THIRD_PARTY.md).
