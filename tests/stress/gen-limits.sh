#!/bin/sh
# SPDX-License-Identifier: MIT
# Emit one stress input on stdout: gen-limits.sh <case> [size].
#
# Each program is valid C89 and returns 0 when the compiler handled every
# object correctly, so the same source can be built with gcc and with xcc and
# the exit codes compared. Sizes default to the values in the limit inventory
# of the dynamic-limits plan and are well above the old fixed tables.
set -eu

case_name=${1:?usage: gen-limits.sh <case> [size]}

case "$case_name" in
    struct_members) n=${2:-5000} ;;   # members in one struct (old limit 127)
    locals)         n=${2:-8000} ;;   # locals in one function (old limit 1024)
    typedefs)       n=${2:-20000} ;;  # typedef names (old limit 1024)
    enums)          n=${2:-50000} ;;  # enumerators (old limit 4096)
    filescope)      n=${2:-100000} ;; # file-scope declarations (old limit 4096)
    struct_nest)    n=${2:-500} ;;    # nested struct depth (old limit 6); s.m.m... counts toward the depth limit
    struct_access)  n=${2:-5000} ;;   # store to and sum every member of one struct
    struct_dag)     n=${2:-28} ;;     # each level nests the previous one twice
    block_nest)     n=${2:-800} ;;    # nested blocks (old limit 256)
    block_nest_deep) n=${2:-3000} ;;  # beyond the depth limit (const-prop crashed near 2000 before B5a)
    expr_paren_deep) n=${2:-200000} ;; # nested parentheses, beyond the parser stack limit (YYMAXDEPTH)
    expr_chain_deep) n=${2:-5000} ;;  # left-associative chain a+a+...: tree depth beyond the limit
    expr_nest_ok)   n=${2:-300} ;;    # nested parentheses inside the limit
    ptr_decl_deep)  n=${2:-200000} ;; # int ***...*p, beyond the parser stack limit
    paren_decl_deep) n=${2:-200000} ;; # int ((((x)))), beyond the parser stack limit
    struct_nest_deep) n=${2:-100000} ;; # nested struct definitions, beyond the parser stack limit
    const_binds)    n=${2:-5000} ;;   # live constant bindings in const-prop (old limit 1024)
    struct_tags)    n=${2:-5000} ;;   # struct tags (old limit 256)
    enum_tags)      n=${2:-5000} ;;   # enum tags (old limit 256)
    *) echo "gen-limits: unknown case '$case_name'" >&2; exit 2 ;;
esac

case "$case_name" in
struct_members)
    awk -v n="$n" 'BEGIN {
        print "struct S {";
        for (i = 0; i < n; i++) printf "    int m%d;\n", i;
        print "};";
        print "int main(void)";
        print "{";
        print "    struct S s;";
        print "    s.m0 = 1;";
        printf "    s.m%d = 2;\n", n - 1;
        printf "    if (sizeof(struct S) != %d) return 1;\n", n * 4;
        printf "    if ((char *)&s.m%d - (char *)&s != %d) return 2;\n", n - 1, (n - 1) * 4;
        printf "    return s.m0 + s.m%d == 3 ? 0 : 3;\n", n - 1;
        print "}";
    }' ;;
locals)
    awk -v n="$n" 'BEGIN {
        print "int main(void)";
        print "{";
        for (i = 0; i < n; i++) printf "    int v%d;\n", i;
        print "    long sum = 0;";
        for (i = 0; i < n; i++) printf "    v%d = %d;\n", i, i;
        for (i = 0; i < n; i++) printf "    sum += v%d;\n", i;
        printf "    return sum == %d ? 0 : 1;\n", n * (n - 1) / 2;
        print "}";
    }' ;;
typedefs)
    awk -v n="$n" 'BEGIN {
        for (i = 0; i < n; i++) printf "typedef int T%d;\n", i;
        print "int main(void)";
        print "{";
        printf "    T%d a = 7;\n", n - 1;
        print "    T0 b = 5;";
        print "    return a + b == 12 ? 0 : 1;";
        print "}";
    }' ;;
enums)
    awk -v n="$n" 'BEGIN {
        print "enum E {";
        for (i = 0; i < n; i++) printf "    E%d,\n", i;
        print "    E_LAST";
        print "};";
        print "int main(void)";
        print "{";
        printf "    if (E%d != %d) return 1;\n", n - 1, n - 1;
        printf "    return E_LAST == %d ? 0 : 2;\n", n;
        print "}";
    }' ;;
filescope)
    awk -v n="$n" 'BEGIN {
        h = n / 2;
        for (i = 0; i < h; i++) printf "int g%d = %d;\n", i, i;
        for (i = 0; i < h; i++) printf "int fn%d(void);\n", i;
        print "int main(void)";
        print "{";
        printf "    if (g%d != %d) return 1;\n", h - 1, h - 1;
        printf "    return g0 + g%d == %d ? 0 : 2;\n", h - 1, h - 1;
        print "}";
    }' ;;
struct_nest)
    awk -v n="$n" 'BEGIN {
        print "struct N0 { int v; };";
        for (i = 1; i < n; i++) printf "struct N%d { struct N%d m; };\n", i, i - 1;
        print "int main(void)";
        print "{";
        printf "    struct N%d s;\n", n - 1;
        printf "    s";
        for (i = 1; i < n; i++) printf ".m";
        print ".v = 9;";
        printf "    if (sizeof(struct N%d) != sizeof(int)) return 1;\n", n - 1;
        printf "    return s";
        for (i = 1; i < n; i++) printf ".m";
        print ".v == 9 ? 0 : 2;";
        print "}";
    }' ;;
struct_access)
    awk -v n="$n" 'BEGIN {
        print "struct S {";
        for (i = 0; i < n; i++) printf "    int m%d;\n", i;
        print "};";
        print "int main(void)";
        print "{";
        print "    struct S s;";
        print "    long sum = 0;";
        for (i = 0; i < n; i++) printf "    s.m%d = %d;\n", i, i;
        for (i = 0; i < n; i++) printf "    sum += s.m%d;\n", i;
        printf "    return sum == %d ? 0 : 1;\n", n * (n - 1) / 2;
        print "}";
    }' ;;
struct_dag)
    awk -v n="$n" 'BEGIN {
        print "struct D0 { int v; };";
        for (i = 1; i < n; i++)
            printf "struct D%d { struct D%d a; struct D%d b; };\n", i, i - 1, i - 1;
        print "int main(void)";
        print "{";
        printf "    if (sizeof(struct D%d) != 4UL << %d) return 1;\n", n - 1, n - 1;
        printf "    if (sizeof(struct D%d) != 2 * sizeof(struct D%d)) return 2;\n", n - 1, n - 2;
        print "    return 0;";
        print "}";
    }' ;;
expr_paren_deep|expr_nest_ok)
    awk -v n="$n" 'BEGIN {
        print "int main(void)";
        print "{";
        printf "    int x = ";
        for (i = 0; i < n; i++) printf "(";
        printf "1";
        for (i = 0; i < n; i++) printf ")";
        print ";";
        print "    return x == 1 ? 0 : 1;";
        print "}";
    }' ;;
expr_chain_deep)
    awk -v n="$n" 'BEGIN {
        print "int main(void)";
        print "{";
        print "    int a = 1;";
        printf "    int x = a";
        for (i = 1; i < n; i++) printf " + a";
        print ";";
        printf "    return x == %d ? 0 : 1;\n", n;
        print "}";
    }' ;;
ptr_decl_deep)
    awk -v n="$n" 'BEGIN {
        printf "int ";
        for (i = 0; i < n; i++) printf "*";
        print "p;";
        print "int main(void) { return p == 0 ? 0 : 1; }";
    }' ;;
paren_decl_deep)
    awk -v n="$n" 'BEGIN {
        printf "int ";
        for (i = 0; i < n; i++) printf "(";
        printf "x";
        for (i = 0; i < n; i++) printf ")";
        print ";";
        print "int main(void) { return x == 0 ? 0 : 1; }";
    }' ;;
struct_nest_deep)
    awk -v n="$n" 'BEGIN {
        for (i = 0; i < n; i++) printf "struct S%d { ", i;
        printf "int v; ";
        for (i = n - 1; i >= 1; i--) printf "} m%d; ", i;
        print "};";
        print "int main(void) { return sizeof(struct S0) == sizeof(int) ? 0 : 1; }";
    }' ;;
block_nest|block_nest_deep)
    awk -v n="$n" 'BEGIN {
        print "int main(void)";
        print "{";
        print "    long s = 0;";
        for (i = 0; i < n; i++) {
            print "    {";
            printf "    int a%d = %d;\n", i, i;
            printf "    s += a%d;\n", i;
        }
        for (i = 0; i < n; i++) print "    }";
        printf "    return s == %d ? 0 : 1;\n", n * (n - 1) / 2;
        print "}";
    }' ;;
const_binds)
    awk -v n="$n" 'BEGIN {
        print "int main(void)";
        print "{";
        print "    long sum = 0;";
        for (i = 0; i < n; i++) printf "    int c%d = %d;\n", i, i + 1;
        print "    if (sum == 0) {";
        for (i = 0; i < n; i += 2) printf "        c%d = %d;\n", i, i + 7;
        print "    } else {";
        for (i = 1; i < n; i += 2) printf "        c%d = %d;\n", i, i + 9;
        print "    }";
        for (i = 0; i < n; i++) printf "    sum += c%d;\n", i;
        s = 0;
        for (i = 0; i < n; i++) s += (i % 2 == 0) ? i + 7 : i + 1;
        printf "    return sum == %d ? 0 : 1;\n", s;
        print "}";
    }' ;;
struct_tags)
    awk -v n="$n" 'BEGIN {
        for (i = 0; i < n; i++) printf "struct T%d { int v; };\n", i;
        print "int main(void)";
        print "{";
        printf "    struct T%d a;\n", n - 1;
        print "    struct T0 b;";
        print "    a.v = 3;";
        print "    b.v = 4;";
        print "    return a.v + b.v == 7 ? 0 : 1;";
        print "}";
    }' ;;
enum_tags)
    awk -v n="$n" 'BEGIN {
        for (i = 0; i < n; i++) printf "enum G%d { G%d_A = %d };\n", i, i, i;
        print "int main(void)";
        print "{";
        printf "    enum G%d x = G%d_A;\n", n - 1, n - 1;
        printf "    return x == %d ? 0 : 1;\n", n - 1;
        print "}";
    }' ;;
esac
