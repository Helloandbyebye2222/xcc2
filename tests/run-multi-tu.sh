#!/bin/sh
# SPDX-License-Identifier: MIT
# Multi-translation-unit determinism test (reentrancy track, C0).
#
# Compile every valid case in tests/cases once per process ("solo"), then
# compile all of them in ONE process (xcc -S a.c b.c ...) in several orders
# and require byte-identical assembly. State leaking from one translation
# unit into the next (typedefs, tags, scopes, literal ids, const-prop
# bindings, ...) shows up as a diff. The same test must keep passing after
# the compiler state moves into a context object (plan C1-C4).
#
# Usage: tests/run-multi-tu.sh [seed ...]    (XCC overrides ./xcc)
# Seeds shuffle the compile order; "0" is the plain sorted order and "-1" is
# the reverse. Default seeds: 0 -1 1 2 3.
set -u

XCC=${XCC:-./xcc}
case $XCC in /*) ;; *) XCC=$PWD/$XCC ;; esac
SRC=${XCC_MULTI_DIR:-tests/cases}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
seeds=${*:-0 -1 1 2 3}

mkdir "$TMP/in" "$TMP/solo"
good=0
for f in "$SRC"/*.c; do
    grep -q 'expect-error' "$f" && continue
    name=$(basename "$f")
    cp "$f" "$TMP/in/$name"
    if (cd "$TMP/in" && "$XCC" -S "$name" 2> /dev/null); then
        mv "$TMP/in/${name%.c}.s" "$TMP/solo/"
        echo "$name" >> "$TMP/list"
    else
        rm -f "$TMP/in/$name"
    fi
    good=$((good + 1))
done
n=$(wc -l < "$TMP/list")
echo "multi-tu: $n valid cases (of $good scanned)"

pass=0
fail=0
for seed in $seeds; do
    case $seed in
        0)  sort "$TMP/list" > "$TMP/order" ;;
        -1) sort -r "$TMP/list" > "$TMP/order" ;;
        *)  awk -v s="$seed" 'BEGIN { srand(s) } { print rand() "\t" $0 }' \
                "$TMP/list" | sort -k1,1 | cut -f2 > "$TMP/order" ;;
    esac
    rm -rf "$TMP/out"
    mkdir "$TMP/out"
    # shellcheck disable=SC2046
    if ! (cd "$TMP/in" && "$XCC" -S $(cat "$TMP/order") 2> "$TMP/err"); then
        echo "FAIL seed $seed: one-process compile failed: $(head -1 "$TMP/err")"
        fail=$((fail + 1))
        continue
    fi
    bad=0
    while read -r name; do
        s=${name%.c}.s
        mv "$TMP/in/$s" "$TMP/out/$s"
        if ! cmp -s "$TMP/solo/$s" "$TMP/out/$s"; then
            [ "$bad" -lt 5 ] && echo "  DIFF $name"
            bad=$((bad + 1))
        fi
    done < "$TMP/order"
    if [ "$bad" -eq 0 ]; then
        echo "ok   seed $seed: $n units in one process match solo output"
        pass=$((pass + 1))
    else
        echo "FAIL seed $seed: $bad units differ from solo output"
        fail=$((fail + 1))
    fi
done
echo "----"
echo "$pass multi-TU orders passed, $fail failed"
[ "$fail" -eq 0 ]
