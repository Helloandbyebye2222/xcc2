# xcc examples

Small programs for xcc.

## Runnable programs

Each `main` returns a value you can inspect with `echo $?` after running the
binary.

| File             | What it does                         | Exit code |
| ---------------- | ------------------------------------ | --------- |
| `primes.c`       | Count primes ≤ 100                   | 25        |
| `fibonacci.c`    | `fib(10)`                            | 55        |
| `gcd.c`          | `gcd(48, 18)`                        | 6         |
| `pointer_swap.c` | Swap via `int *`, return `x + y`     | 30        |
| `bsort.c`        | Bubble sort `int[5]`, return `a[0]`  | 3         |
| `star_bfs.c`     | BFS best path, decimal-coded nodes   | 15        |
| `matmul.c`       | 3x3 matrix multiply + weighted trace | 38        |
| `critter.c`      | Multi-species 8x8 world simulation   | 20        |
| `job_queue.c`    | Macro-generated configurable queue   | 67        |
| `warnex.c`       | Warning demo (compiles; see stderr)  | 42        |
| `bytecode_vm.c`  | Stack bytecode interpreter, computes 5! | 120    |
| `xtea.c`         | XTEA encrypt/decrypt round trip      | 0         |
| `unsigned_checksum.c` | Unsigned-byte checksum          | 100       |
| `cfg.c`          | `goto`-based error/cleanup control flow | 0      |
| `typehell.c`     | Function-pointer typedef, nested calls, pointer cast | 0 |
| `cocp.c`         | Constant propagation input           | 57        |
| `coptf.c`        | Constant folding input               | 57        |
| `dcee.c`         | Dead-code elimination input          | 0         |
| `array.c`        | Local array initializer              | 0         |
| `brace.c`        | Deeply nested blocks                 | 0         |
| `vsmall.c`       | Tiny program for checking assembly size | 0      |
| `vvsmall.c`      | Smallest valid program               | 0         |

`critter.c` is a multi-species Cornell-style simulation on an 8x8 grid: three
critters (herbivore, carnivore, scavenger) with function-pointer brains, BFS
scent, collisions, struct-by-value snapshots, and a long checksum exit code.

`matmul.c` is a brace-initializer showcase: unsized multidimensional arrays with
both flat and nested initializers (`int A[][3]`, `int B[][3]`), a 1-D unsized
`long weight[]`, and scalar brace init (`int scale = {2}`). It multiplies two
3x3 matrices, takes a weighted trace, scales it, and returns the result mod 256.

`job_queue.c` is the native-preprocessor showcase. Headers under `job_queue/`
use `#pragma once`, nested includes, validated `-D` configuration, an X-macro
command list, stringification, and token pasting to generate a typed queue API.
It calls libc `puts` through a manual fixed-signature declaration to print the
compiled capacity, scheduling mode, and processing order. The default FIFO
build returns `67`; priority scheduling changes the order and returns `159`:

```sh
./xcc examples/job_queue.c \
    -DJOB_QUEUE_ENABLE_PRIORITY=1 \
    -DJOB_QUEUE_VERBOSE_BUILD=1 \
    -o /tmp/job_queue
/tmp/job_queue; echo $?   # -> 159
```

Inspect the fully generated, marker-free C while keeping build messages on
stderr:

```sh
./xcc -E examples/job_queue.c \
    -DJOB_QUEUE_ENABLE_PRIORITY=1 \
    -DJOB_QUEUE_VERBOSE_BUILD=1 \
    -o /tmp/job_queue.i
```

Invalid configuration is rejected during preprocessing:

```sh
./xcc examples/job_queue.c -DJOB_QUEUE_CAPACITY=4
# error: #error JOB_QUEUE_CAPACITY must hold at least five jobs
```

`warnex.c` is a **deliberately sloppy** C89 program: it triggers many default
xcc warnings (implicit declarations, unprototyped calls, `char` overflow, old-
style definitions, bare `return` in a non-void function) but still links and
returns `42`. Compare stderr from xcc with a normal example like `gcd.c`.

## Error demonstration (`errnop.c`)

`errnop.c` is a **deliberately broken** pointer program. xcc should reject it
with multiple errors and notes: carets, conflicting-type spans, incompatible
assignments and comparisons, void `*` dereference, bad calls, redeclaration, and
non-lvalue address-of.

```sh
./xcc examples/errnop.c          # diagnostic tour on stderr
./examples/build.sh              # treats errnop as an expected-failure demo
```

## Build and run

From the repository root (after `make`):

```sh
./examples/build.sh
```

Or one runnable file by hand:

```sh
./xcc examples/primes.c -o /tmp/primes
/tmp/primes
echo $?    # -> 25
```

To keep the assembly instead:

```sh
./xcc -S examples/primes.c -o /tmp/primes.s
```

The build script compiles and links every runnable `examples/*.c` file through
xcc's driver mode, runs each binary, and prints its exit code. Files containing
`xcc-expect-error` in a comment (currently `errnop.c`) are compiled expecting
failure; their diagnostics are printed instead. Files with `xcc-expect-warning`
(currently `warnex.c`) must compile and run successfully; warnings on stderr are
expected and shown, not treated as failure.
