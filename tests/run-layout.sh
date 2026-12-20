#!/bin/sh
# SPDX-License-Identifier: MIT
# Struct layout differential test: generate random structs and unions (mixed
# scalar types, arrays, nested records, bit-fields), then compare every
# sizeof and offsetof that xcc computes with gcc's.
# Usage: tests/run-layout.sh [seed ...]    (XCC overrides ./xcc)
set -u

XCC=${XCC:-./xcc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
seeds=${*:-1 2 3 4 5 6 7 8}
# Bit-field probability (0.2 by default; set XCC_LAYOUT_BITFIELDS=0 to turn off).
BITP=${XCC_LAYOUT_BITFIELDS:-0.2}

gen() {
    awk -v seed="$1" -v bitp="$BITP" 'BEGIN {
        srand(seed);
        ntypes = split("char,short,int,long,float,double,void *,long double,unsigned char,unsigned short", T, ",");
        nrec = 60;
        print "#include <stdio.h>";
        for (r = 0; r < nrec; r++) {
            kw = (rand() < 0.25) ? "union" : "struct";
            kind[r] = kw;
            n = 1 + int(rand() * 12);
            nm[r] = n;
            printf "%s R%d {\n", kw, r;
            for (i = 0; i < n; i++) {
                p = rand();
                name[r, i] = "";
                if (p < bitp && kw == "struct") {
                    printf "    %s b%d_%d : %d;\n", (rand() < 0.5 ? "int" : "unsigned"), r, i, 1 + int(rand() * 20);
                } else if (p < 0.35 && r > 0) {
                    q = int(rand() * r);
                    name[r, i] = "m" r "_" i;
                    printf "    %s R%d %s;\n", kind[q], q, name[r, i];
                } else if (p < 0.55) {
                    name[r, i] = "a" r "_" i;
                    printf "    %s %s[%d];\n", T[1 + int(rand() * ntypes)], name[r, i], 1 + int(rand() * 5);
                } else {
                    name[r, i] = "f" r "_" i;
                    printf "    %s %s;\n", T[1 + int(rand() * ntypes)], name[r, i];
                }
            }
            print "};";
        }
        print "#define OFF(t, m) ((unsigned long)&((t *)0)->m)";
        print "int main(void) {";
        for (r = 0; r < nrec; r++) {
            printf "    printf(\"R%d size %%lu\\n\", (unsigned long)sizeof(%s R%d));\n", r, kind[r], r;
            for (i = 0; i < nm[r]; i++) {
                if (name[r, i] == "") continue;
                printf "    printf(\"R%d.%s %%lu\\n\", OFF(%s R%d, %s));\n", r, name[r, i], kind[r], r, name[r, i];
            }
        }
        print "    return 0;";
        print "}";
    }'
}

pass=0
fail=0
for seed in $seeds; do
    gen "$seed" > "$TMP/l$seed.c"
    if ! gcc -w "$TMP/l$seed.c" -o "$TMP/gcc$seed" 2> "$TMP/gcc.err"; then
        echo "FAIL layout-seed-$seed: gcc rejected the generated program"
        sed 's/^/      /' "$TMP/gcc.err" | head -5
        fail=$((fail + 1))
        continue
    fi
    if ! $XCC -S "$TMP/l$seed.c" -o "$TMP/x$seed.s" 2> "$TMP/xcc.err" ||
       ! gcc "$TMP/x$seed.s" -o "$TMP/xcc$seed" 2>> "$TMP/xcc.err"; then
        echo "FAIL layout-seed-$seed: xcc could not build the program"
        sed 's/^/      /' "$TMP/xcc.err" | head -5
        fail=$((fail + 1))
        continue
    fi
    "$TMP/gcc$seed" > "$TMP/gcc.out"
    "$TMP/xcc$seed" > "$TMP/xcc.out"
    if cmp -s "$TMP/gcc.out" "$TMP/xcc.out"; then
        echo "ok   layout-seed-$seed"
        pass=$((pass + 1))
    else
        echo "FAIL layout-seed-$seed: layouts differ (gcc left, xcc right)"
        diff "$TMP/gcc.out" "$TMP/xcc.out" | head -6 | sed 's/^/      /'
        fail=$((fail + 1))
    fi
done
echo "$pass layout seeds passed, $fail failed"
[ "$fail" -eq 0 ]
