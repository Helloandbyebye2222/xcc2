/* SPDX-License-Identifier: MIT */
/* expect: 0 */
enum E { P };
int main(void)
{
    { enum E { Q = 2 }; enum E v = Q; if (v != 2) return 1; }
    { struct E { int a; } s; s.a = 0; if (s.a) return 2; }
    { enum E v = P; return v; }
}
