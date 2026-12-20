/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* 12 levels of nested structs, past the old limit of 6. */
struct L0 { int v; };
struct L1 { struct L0 m; int pad1; };
struct L2 { struct L1 m; int pad2; };
struct L3 { struct L2 m; int pad3; };
struct L4 { struct L3 m; int pad4; };
struct L5 { struct L4 m; int pad5; };
struct L6 { struct L5 m; int pad6; };
struct L7 { struct L6 m; int pad7; };
struct L8 { struct L7 m; int pad8; };
struct L9 { struct L8 m; int pad9; };
struct L10 { struct L9 m; int pad10; };
struct L11 { struct L10 m; int pad11; };

int main(void) {
    struct L11 s;
    s.m.m.m.m.m.m.m.m.m.m.m.v = 41;
    s.pad11 = 1;
    if (sizeof(struct L11) != 12 * sizeof(int)) return 1;
    return s.m.m.m.m.m.m.m.m.m.m.m.v + s.pad11 == 42 ? 0 : 2;
}
