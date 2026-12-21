/* SPDX-License-Identifier: MIT */
/* expect-error: syntax error, unexpected ';', expecting IDENT or TYPEDEF_NAME or '*' or '(' */
int a, b,;
int main(void) { return 0; }
