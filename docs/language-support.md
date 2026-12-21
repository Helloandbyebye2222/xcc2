# Language support

xcc targets C89. This page lists what works and what does not.

## Types and declarations

- `char`, `short`, `int`, `long` (signed and unsigned), `float`, `double`,
  `long double`, `void`
- Pointers, N-dimensional arrays, function pointers, parenthesized declarators
- `struct`, `union` (tagged or anonymous, forward declarations, bit-fields with
  the same layout as GCC), `enum`, `typedef`, with block scoping
- `const`, `volatile`, `extern`, `static`, `auto`, `register`
- Scalar and brace initializers, inferred array bounds, string initialization
  of `char[]` and `wchar_t[]`, file-scope address constants

## Expressions and statements

- All C89 operators, casts, `sizeof`, usual arithmetic conversions
- Integer, floating, character and string literals, including wide forms
- `if`, `while`, `do`, `for`, `switch`, `break`, `continue`, `return`, `goto`
- Prototyped, unprototyped and variadic function calls

## Preprocessor

Object-like and function-like macros, `#`, `##`, conditionals, `#include`,
`#line`, `#error`, `#pragma once`, `#pragma message`, trigraphs, predefined
macros and `__XCC__`. See [`src/cpp/README.md`](../src/cpp/README.md).

## Not supported

- More than one declarator per declaration at file scope (`int a, b;`,
  `typedef int A, *B;`)
- Old-style (K&R) function definitions and implicit `int`
- `long long`, variable-length arrays, designated initializers, compound
  literals, declarations in `for`
- `__typeof__`, `__attribute__`, inline assembly

`//` comments and mixed declarations and statements are accepted as extensions.

## Implementation-defined behavior

- Plain `char` is unsigned. `long` and pointers are 64 bits.
- Multi-character constants pack up to four bytes left to right
  (`'ab' == 0x6162`).
- Source and ordinary string literals are UTF-8. `wchar_t` is 32 bits and each
  source character becomes one Unicode scalar value. A numeric escape gives one
  code unit directly. Mixing ordinary and wide adjacent strings gives a wide
  string.

## Diagnostics

Errors and warnings report `file:line:col` with a caret and notes. Warnings are
controlled by `-W<name>`, `-Wno-<name>`, `-Wall`, `-w` and `-Werror`;
`--help-warnings` lists them. `-Wall` enables warnings that are off by default,
so it differs from GCC's `-Wall`.
