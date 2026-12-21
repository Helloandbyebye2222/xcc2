# ABI notes

xcc follows the System V AMD64 ABI.

## Structs and unions

Passing and returning structs and unions by value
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

## Floating point

Scalar `float` and `double` use SSE registers and the SysV
AMD64 calling convention. Scalar `long double` is a 16-byte, 16-aligned,
memory-resident F80 value with x87 arithmetic, comparisons, loads/stores, all
integer/`float`/`double` conversions, 16-byte stack arguments, and `ST(0)`
returns. Mixed-signature calls and returns are tested in both directions
against GCC. `L`-suffixed literals retain x87 precision, and local-static and
file-scope F80 initializers emit deterministic zero padding. An x87
stack-register allocator is a possible later optimization, not a correctness
prerequisite.

## setjmp and longjmp

Hosted non-local control flow via `<setjmp.h>` is supported on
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
[`include/README.md`](../include/README.md#setjmp--longjmp).
