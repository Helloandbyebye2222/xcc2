#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate the float-struct interop pairs in tests/abi.

Writes float_struct_{callee,caller}_{xcc,gcc}.c and the variadic variants
float_vararg_{callee,caller}_{xcc,gcc}.c (records read with va_arg).  The callee file defines
ret_X / take_* functions for every record type below; the caller file fills
records, calls them and checks every member.  xcc-callee pairs with
gcc-caller and the reverse, so both sides of each classification are checked
against gcc.  Rerun after editing TYPES: python3 tests/abi/gen_float_structs.py
"""
import os

# name -> (declaration, [(access, ctype or 'bit5')], union_member_only)
TYPES = {
    "F1":  ("struct F1 { float a; }", [("a", "float")]),
    "F2":  ("struct F2 { float a, b; }", [("a", "float"), ("b", "float")]),
    "F3":  ("struct F3 { float a, b, c; }",
            [("a", "float"), ("b", "float"), ("c", "float")]),
    "F4":  ("struct F4 { float a, b, c, d; }",
            [(m, "float") for m in "abcd"]),
    "FA5": ("struct FA5 { float v[5]; }", [("v[%d]" % i, "float") for i in range(5)]),
    "D1":  ("struct D1 { double a; }", [("a", "double")]),
    "DD":  ("struct DD { double a, b; }", [("a", "double"), ("b", "double")]),
    "DF":  ("struct DF { double a; float b; }", [("a", "double"), ("b", "float")]),
    "FFD": ("struct FFD { float a, b; double c; }",
            [("a", "float"), ("b", "float"), ("c", "double")]),
    "IF":  ("struct IF { int a; float b; }", [("a", "int"), ("b", "float")]),
    "IIF": ("struct IIF { int a, b; float c; }",
            [("a", "int"), ("b", "int"), ("c", "float")]),
    "CF":  ("struct CF { char a[3]; float b; }",
            [("a[0]", "char"), ("a[1]", "char"), ("a[2]", "char"), ("b", "float")]),
    "LD":  ("struct LD { long a; double b; }", [("a", "long"), ("b", "double")]),
    "DL":  ("struct DL { double a; long b; }", [("a", "double"), ("b", "long")]),
    "FFL": ("struct FFL { float a, b; long c; }",
            [("a", "float"), ("b", "float"), ("c", "long")]),
    "UIF": ("union UIF { int a; float b; }", [("a", "int")]),
    "UDL": ("union UDL { double a; long b; }", [("b", "long")]),
    "UFD": ("union UFD { float a; double b; }", [("b", "double")]),
    "NEST": ("struct NEST { struct { float x, y; } p; struct { float z; int w; } q; }",
             [("p.x", "float"), ("p.y", "float"), ("q.z", "float"), ("q.w", "int")]),
    "BF":  ("struct BF { float a; int b : 5; }", [("a", "float"), ("b", "bit5")]),
    "DA2": ("struct DA2 { double v[2]; }", [("v[0]", "double"), ("v[1]", "double")]),
    # long double members are class X87: always passed in memory (16-byte
    # aligned); a record that is exactly one long double returns in %st0,
    # every other one through sret.
    "XL1": ("struct XL1 { long double a; }", [("a", "long double")]),
    "XLA": ("struct XLA { long double v[1]; }", [("v[0]", "long double")]),
    "XLN": ("struct XLN { struct { long double x; } p; }", [("p.x", "long double")]),
    "UXL": ("union UXL { long double a; long double b; }", [("b", "long double")]),
    "XL2": ("struct XL2 { long double a, b; }", [("a", "long double"), ("b", "long double")]),
    "XLI": ("struct XLI { long double a; int b; }", [("a", "long double"), ("b", "int")]),
    "XIL": ("struct XIL { char c; long double a; }", [("c", "char"), ("a", "long double")]),
    "XLD": ("struct XLD { double d; long double a; }", [("d", "double"), ("a", "long double")]),
    "UXI": ("union UXI { long double a; int b; }", [("a", "long double")]),
    "UXD": ("union UXD { long double a; double b; }", [("a", "long double")]),
}

def tag(name):
    return ("union " if name.startswith("U") and name != "UNKNOWN" and
            TYPES[name][0].startswith("union") else "struct ") + name

def val(ct, j):
    if ct == "bit5":
        return "((n + %d) & 15)" % j
    if ct in ("float", "double", "long double"):
        return "(%s)((n * 7 + %d) * 0.5)" % (ct, j + 1)
    return "(%s)(n * 7 + %d)" % (ct, j + 1)

def helpers(name):
    decl, members = TYPES[name]
    t = tag(name)
    fill = ["static %s fill_%s(int n)\n{\n    %s s;\n    memset(&s, 0, sizeof s);" % (t, name, t)]
    chk = ["static int check_%s(%s s, int n)\n{\n    int bad = 0;" % (name, t)]
    for j, (acc, ct) in enumerate(members):
        fill.append("    s.%s = %s;" % (acc, val(ct, j)))
        chk.append("    bad += s.%s != %s;" % (acc, val(ct, j)))
    fill.append("    return s;\n}")
    chk.append("    return bad;\n}")
    return "\n".join(fill) + "\n\n" + "\n".join(chk) + "\n"

def protos(name):
    t = tag(name)
    return ("%s ret_%s(int n);\n"
            "int take_%s(%s s, int n);\n"
            "int take_gpr5_%s(long a1, long a2, long a3, long a4, long a5, %s s, long t, int n);\n"
            "int take_xmm7_%s(double d1, double d2, double d3, double d4, double d5, double d6, double d7, %s s, double t, int n);\n"
            "int take_mix_%s(%s s, int i, %s u, double d, int n);\n"
            % (t, name, name, t, name, t, name, t, name, t, t))

def callee(name):
    t = tag(name)
    return (
"%s ret_%s(int n) { return fill_%s(n); }\n"
"int take_%s(%s s, int n) { return check_%s(s, n); }\n"
"int take_gpr5_%s(long a1, long a2, long a3, long a4, long a5, %s s, long t, int n)\n"
"{\n    return (a1 != 1) + (a2 != 2) + (a3 != 3) + (a4 != 4) + (a5 != 5) +\n"
"           (t != 99) + check_%s(s, n);\n}\n"
"int take_xmm7_%s(double d1, double d2, double d3, double d4, double d5, double d6, double d7, %s s, double t, int n)\n"
"{\n    return (d1 != 1.5) + (d2 != 2.5) + (d3 != 3.5) + (d4 != 4.5) + (d5 != 5.5) +\n"
"           (d6 != 6.5) + (d7 != 7.5) + (t != 99.5) + check_%s(s, n);\n}\n"
"int take_mix_%s(%s s, int i, %s u, double d, int n)\n"
"{\n    return check_%s(s, n) + (i != 42) + check_%s(u, n + 1) + (d != 3.25);\n}\n"
% (t, name, name, name, t, name, name, t, name, name, t, name, name, t, t, name, name))

def caller(name):
    t = tag(name)
    return (
"    { %s v = ret_%s(3); bad += check_%s(v, 3); }\n"
"    bad += take_%s(fill_%s(4), 4);\n"
"    bad += take_gpr5_%s(1, 2, 3, 4, 5, fill_%s(5), 99, 5);\n"
"    bad += take_xmm7_%s(1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, fill_%s(6), 99.5, 6);\n"
"    bad += take_mix_%s(fill_%s(7), 42, fill_%s(8), 3.25, 7);\n"
% (t, name, name, name, name, name, name, name, name, name, name, name))

def build(role, who):
    names = list(TYPES)
    out = ["/* SPDX-License-Identifier: MIT */"]
    if who == "xcc":
        peer = "float_struct_%s_gcc.c" % ("caller" if role == "callee" else "callee")
        out += ["/* expect: 0 */", "/* abi-role: %s */" % role, "/* abi-peer: %s */" % peer]
    out.append("/* Generated by tests/abi/gen_float_structs.py; do not edit by hand. */")
    out.append("#include <string.h>")
    out += [TYPES[n][0] + ";" for n in names]
    out.append("")
    for n in names:
        out.append(helpers(n))
    if role == "callee":
        out += [callee(n) for n in names]
    else:
        out += [protos(n) for n in names]
        out.append("int main(void)\n{\n    int bad = 0;")
        out += [caller(n) for n in names]
        out.append("    return bad != 0;\n}")
    return "\n".join(out) + "\n"


VA_XCC = """typedef struct __va_list_tag {
    unsigned int gp_offset;
    unsigned int fp_offset;
    void *overflow_arg_area;
    void *reg_save_area;
} va_list[1];
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)
#define VCOPY(d, s) (*(d) = *(s))
"""
VA_GCC = "#include <stdarg.h>\n#define VCOPY(d, s) __builtin_va_copy(d, s)\n"

def va_protos(name):
    return ("int vtake_%s(int n, ...);\n"
            "int vgpr_%s(long a1, long a2, long a3, long a4, ...);\n"
            "int vxmm_%s(double d1, double d2, double d3, double d4, double d5, double d6, ...);\n"
            "int vmix_%s(int n, ...);\n"
            "int vexpr_%s(int n, ...);\n" % ((name,) * 5))

def va_callee(name):
    t = tag(name)
    # C89: an array member of an rvalue struct cannot be subscripted.
    scalar = [(j, a, c) for j, (a, c) in enumerate(TYPES[name][1]) if "[" not in a]
    if scalar:
        j0, acc0, ct0 = scalar[0]
        member_line = ("    bad += va_arg(ap, @T@).@ACC0@ != @FIRST@;\n")
        first = "(%s)" % val(ct0, j0)
    else:
        acc0, first = "", ""
        member_line = "    (void)va_arg(ap, @T@);\n"
    return (
"int vtake_@N@(int n, ...)\n{\n    va_list ap; @T@ s; int bad; va_start(ap, n);\n"
"    s = va_arg(ap, @T@); bad = check_@N@(s, n); va_end(ap); return bad;\n}\n"
"int vgpr_@N@(long a1, long a2, long a3, long a4, ...)\n{\n"
"    va_list ap; @T@ s; long a5, t; int n, bad; va_start(ap, a4);\n"
"    a5 = va_arg(ap, long); s = va_arg(ap, @T@); t = va_arg(ap, long);\n"
"    n = va_arg(ap, int); va_end(ap);\n"
"    bad = (a1 != 1) + (a2 != 2) + (a3 != 3) + (a4 != 4) + (a5 != 5) + (t != 99);\n"
"    return bad + check_@N@(s, n);\n}\n"
"int vxmm_@N@(double d1, double d2, double d3, double d4, double d5, double d6, ...)\n{\n"
"    va_list ap; @T@ s; double d7, t; int n, bad; va_start(ap, d6);\n"
"    d7 = va_arg(ap, double); s = va_arg(ap, @T@); t = va_arg(ap, double);\n"
"    n = va_arg(ap, int); va_end(ap);\n"
"    bad = (d1 != 1.5) + (d2 != 2.5) + (d3 != 3.5) + (d4 != 4.5) + (d5 != 5.5) +\n"
"          (d6 != 6.5) + (d7 != 7.5) + (t != 99.5);\n"
"    return bad + check_@N@(s, n);\n}\n"
"int vmix_@N@(int n, ...)\n{\n"
"    va_list ap; @T@ s, u; int i, bad; double d; long l; va_start(ap, n);\n"
"    i = va_arg(ap, int); s = va_arg(ap, @T@); d = va_arg(ap, double);\n"
"    u = va_arg(ap, @T@); l = va_arg(ap, long); va_end(ap);\n"
"    return (i != 42) + check_@N@(s, n) + (d != 3.25) + check_@N@(u, n + 1) +\n"
"           (l != 77);\n}\n"
"static int check2_@N@(@T@ a, @T@ b, int n) { return check_@N@(a, n) + check_@N@(b, n); }\n"
"int vexpr_@N@(int n, ...)\n{\n"
"    va_list ap, ap2; int bad; va_start(ap, n);\n"
"    bad = check_@N@(va_arg(ap, @T@), n);\n"
+ member_line +
"    bad += check2_@N@(va_arg(ap, @T@), va_arg(ap, @T@), n);\n"
"    VCOPY(ap2, ap);\n"
"    { @T@ c1 = va_arg(ap2, @T@); bad += check_@N@(c1, n); }\n"
"    { @T@ c2 = va_arg(ap, @T@); bad += check_@N@(c2, n); }\n"
"    va_end(ap); va_end(ap2); return bad;\n}\n"
    ).replace("@T@", t).replace("@N@", name).replace("@ACC0@", acc0).replace("@FIRST@", first)

def va_caller(name):
    t = tag(name)
    f = "fill_%s(%%d)" % name
    return (
"    bad += vtake_%s(3, %s);\n"
"    bad += vgpr_%s(1, 2, 3, 4, 5L, %s, 99L, 5);\n"
"    bad += vxmm_%s(1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, %s, 99.5, 6);\n"
"    bad += vmix_%s(7, 42, %s, 3.25, %s, 77L);\n"
"    bad += vexpr_%s(9, %s, %s, %s, %s, %s, %s);\n"
% (name, f % 3, name, f % 5, name, f % 6, name, f % 7, f % 8,
   name, f % 9, f % 9, f % 9, f % 9, f % 9, f % 9))

def build_va(role, who):
    names = list(TYPES)
    out = ["/* SPDX-License-Identifier: MIT */"]
    if who == "xcc":
        peer = "float_vararg_%s_gcc.c" % ("caller" if role == "callee" else "callee")
        out += ["/* expect: 0 */", "/* abi-role: %s */" % role, "/* abi-peer: %s */" % peer]
    out.append("/* Generated by tests/abi/gen_float_structs.py; do not edit by hand. */")
    out.append("#include <string.h>")
    if role == "callee":
        out.append(VA_XCC if who == "xcc" else VA_GCC)
    out += [TYPES[n][0] + ";" for n in names]
    out.append("")
    for n in names:
        out.append(helpers(n))
    if role == "callee":
        out += [va_callee(n) for n in names]
    else:
        out += [va_protos(n) for n in names]
        out.append("int main(void)\n{\n    int bad = 0;")
        out += [va_caller(n) for n in names]
        out.append("    return bad != 0;\n}")
    return "\n".join(out) + "\n"

here = os.path.dirname(os.path.abspath(__file__))
for role in ("callee", "caller"):
    for who in ("xcc", "gcc"):
        with open(os.path.join(here, "float_struct_%s_%s.c" % (role, who)), "w") as f:
            f.write(build(role, who))

for role in ("callee", "caller"):
    for who in ("xcc", "gcc"):
        with open(os.path.join(here, "float_vararg_%s_%s.c" % (role, who)), "w") as f:
            f.write(build_va(role, who))
