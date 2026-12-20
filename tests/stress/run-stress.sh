#!/bin/sh
# SPDX-License-Identifier: MIT
# Stress harness for the fixed-limit removal work.
#
# For every case in tests/stress/gen-limits.sh: build with gcc (the reference),
# build with xcc, run both, and compare exit codes. Each case carries an
# expected status in STATUS below:
#   pass  xcc must compile and run it correctly.
#   fail  a known limit still rejects it; xcc must fail with a "too many" or
#         depth diagnostic, not crash. Flip to "pass" in the commit that
#         removes the limit. An unexpected pass is reported as XPASS and fails
#         the run so the table cannot go stale.
#   skip  not run: known to need far more time or memory than a test run
#         should use until a pending fix lands.
# xcc runs under a 2 GB address-space cap (XCC_STRESS_VMEM_KB overrides), so
# runaway memory growth fails the case instead of exhausting the machine.
# Sanitizer builds reserve huge address ranges: set it to "unlimited" there.
#
# XCC_STRESS_SKIP="case ..." skips the named cases (none are skipped by
# default, including under make sanitize).
#
# Depth cases (block_nest_deep, expr_chain_deep, ...) are "fail": xcc rejects
# them with a "nesting too deep" diagnostic (the 1000-level limit of
# XCC_MAX_NEST_DEPTH, or the parser stack limit for the parenthesis, pointer
# and struct cases), never a crash. gcc is not run for fail cases; it gives up
# on the largest inputs itself.
#
# Usage: tests/stress/run-stress.sh [case ...]    (XCC overrides ./xcc)
set -u

XCC=${XCC:-./xcc}
GEN=tests/stress/gen-limits.sh
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# case:status
STATUS="
struct_members:pass
locals:pass
typedefs:pass
enums:pass
filescope:pass
struct_nest:pass
struct_access:pass
struct_dag:pass
block_nest:pass
block_nest_deep:fail
expr_paren_deep:fail
expr_chain_deep:fail
expr_nest_ok:pass
ptr_decl_deep:fail
paren_decl_deep:fail
struct_nest_deep:fail
const_binds:pass
struct_tags:pass
enum_tags:pass
"

if [ "$#" -gt 0 ]; then
    cases="$*"
else
    cases=$(echo "$STATUS" | sed 's/:.*//' | grep .)
fi

# Wall-clock seconds with one decimal, for the timing column.
now() { date +%s.%N; }
elapsed() { awk -v a="$1" -v b="$2" 'BEGIN { printf "%.1f", b - a }'; }

pass=0
fail=0
for c in $cases; do
    want=$(echo "$STATUS" | grep "^$c:" | sed 's/^[^:]*://')
    if [ -z "$want" ]; then
        echo "FAIL $c: no expected status in run-stress.sh"
        fail=$((fail + 1))
        continue
    fi
    case " ${XCC_STRESS_SKIP:-} " in
        *" $c "*) want=skip ;;
    esac
    if [ "$want" = skip ]; then
        echo "skip $c"
        continue
    fi
    src="$TMP/$c.c"
    "$GEN" "$c" > "$src" || { echo "FAIL $c: generator error"; fail=$((fail + 1)); continue; }

    # The reference only matters for cases xcc must compile: gcc itself gives
    # up on the largest depth inputs, so fail cases skip it.
    if [ "$want" = pass ] &&
       { ! gcc -std=c89 -w "$src" -o "$TMP/$c.gcc" 2> "$TMP/gcc.err" ||
         ! "$TMP/$c.gcc"; }; then
        echo "FAIL $c: gcc reference does not build or run clean"
        fail=$((fail + 1))
        continue
    fi

    t0=$(now)
    ( ulimit -v "${XCC_STRESS_VMEM_KB:-2097152}"; exec timeout 120 $XCC -S "$src" -o "$TMP/$c.s" ) 2> "$TMP/$c.err"
    rc=$?
    t1=$(now)
    secs=$(elapsed "$t0" "$t1")

    got=fail
    detail=""
    if [ "$rc" -eq 0 ]; then
        if gcc "$TMP/$c.s" -o "$TMP/$c.xcc" 2> "$TMP/link.err" &&
           "$TMP/$c.xcc"; then
            got=pass
        else
            got=wrong
            detail="assembled program failed (miscompile)"
        fi
    elif [ "$rc" -ge 124 ]; then
        got=crash
        detail="xcc exited $rc (timeout or signal)"
    else
        detail=$(grep -m1 'error:' "$TMP/$c.err" | sed 's/^.*error: //')
        case "$detail" in
            *"too many"*|*"too deeply"*|*"nesting"*|*"translation limit"*) ;;
            *) got=crash; detail="unexpected diagnostic: $detail" ;;
        esac
    fi

    if [ "$got" = "$want" ]; then
        if [ "$want" = pass ]; then
            echo "ok   $c -> pass (${secs}s)"
        else
            echo "xfail $c -> $detail (${secs}s)"
        fi
        pass=$((pass + 1))
    elif [ "$got" = pass ] && [ "$want" = fail ]; then
        echo "XPASS $c: limit is gone; set its status to pass in run-stress.sh"
        fail=$((fail + 1))
    else
        echo "FAIL $c: expected $want, got $got ${detail:+($detail)}"
        fail=$((fail + 1))
    fi
done

echo "----"
echo "$pass stress cases as expected, $fail not"
[ "$fail" -eq 0 ]
