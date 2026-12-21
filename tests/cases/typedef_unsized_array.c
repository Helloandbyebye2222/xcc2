/* SPDX-License-Identifier: MIT */
/* expect: 0 */
/* Completing an array must not change the typedef it came from. */
typedef int V[];
typedef char C[];
V a = {1};
V b = {1, 2, 3};
C s = "ab", t = "abcd";
V tentative;
V after = {1, 2};
static const char names[] = "name";
static int count(void)
{
    static const char local[] = "abc";
    static int table[] = {1, 2, 3};
    static V shared = {1, 2, 3, 4};
    return sizeof local + sizeof table / sizeof table[0] +
           sizeof shared / sizeof shared[0] + sizeof names;
}
int main(void)
{
    V x = {1, 2};
    V y = {1, 2, 3, 4};
    C u = "a", w = {"abc"};
    if (sizeof a != sizeof(int) || sizeof b != 3 * sizeof(int)) return 1;
    if (sizeof s != 3 || sizeof t != 5) return 2;
    if (sizeof x != 2 * sizeof(int) || sizeof y != 4 * sizeof(int)) return 3;
    if (sizeof u != 2 || sizeof w != 4) return 4;
    if (count() != 4 + 3 + 4 + 5) return 5;
    return sizeof after != 2 * sizeof(int);
}
