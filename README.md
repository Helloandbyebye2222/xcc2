# xcc

xcc is a C compiler for x86-64 Linux, written from scratch in C. It implements a
large part of C89, emits AT&T-syntax assembly following the System V ABI, and
uses `gcc` (or `$CC`) to assemble and link.

## Build

You need x86-64 Linux, `make`, `bison` and a C compiler.

```sh
make
```

## Usage

```sh
./xcc main.c helper.c -o program   # compile and link
./xcc -S program.c -o program.s    # assembly only
./xcc -c program.c -o program.o    # object file only
./xcc -E program.c                 # preprocess only
```

`-I`, `-D`, `-U` and `-W` flags work as you would expect. xcc finds its bundled
headers on its own. Run `./xcc --help` for all options.

[`examples/`](examples/) contains small programs; `./examples/build.sh` builds
and runs them.

## Language support

Supported: the C89 integer and floating types, pointers (including function
pointers), arrays, structs, unions, bit-fields, enums, `typedef`, all C89
statements, a C preprocessor, and struct passing that interoperates with GCC.

Main limitations:

- Only one declarator per declaration at file scope: `int a, b;` is rejected
  there, but accepted inside functions and struct bodies.
- No old-style (K&R) function definitions and no implicit `int`.
- No C99 features such as `long long`, variable-length arrays, designated
  initializers or compound literals. `//` comments and mixed declarations and
  statements are accepted.
- No GNU extensions such as `__typeof__`, `__attribute__` or inline assembly.
- The standard library headers are partial.

See [language support](docs/language-support.md) for details.

## How it works

```
source -> preprocessor -> parser -> AST -> semantic analysis
       -> LIR (CFG, SSA) -> optimizer -> register allocator -> x86-64 assembly
```

[Compiler internals](docs/internals.md) describes each stage and the debugging
flags.

## Testing

```sh
make test       # unit, ABI, preprocessor and acceptance tests
make sanitize   # the same code under AddressSanitizer and UBSan
```

The scripts in [`repos/`](repos/) build and check pinned versions of jsmn,
uthash, zlib and Lua with xcc.

## Documentation

| Document | Covers |
| --- | --- |
| [Language support](docs/language-support.md) | features and limitations |
| [Compiler internals](docs/internals.md) | pipeline, optimizer, debug flags |
| [ABI notes](docs/abi.md) | structs, floating point, `setjmp` |
| [Builtins](docs/builtins.md) | `__builtin_*` forms and predefined macros |
| [Preprocessor](src/cpp/README.md) | support matrix and design |
| [Headers](include/README.md) | bundled headers and the POSIX tier |
| [Examples](examples/README.md) | example programs |
| [Third-party builds](repos/README.md) | how the external projects are checked |
| [Contributing](AGENTS.md) | guide for contributors and coding agents |

## License

MIT, see [LICENSE](LICENSE). Build-time tool credits are in
[THIRD_PARTY.md](THIRD_PARTY.md).
