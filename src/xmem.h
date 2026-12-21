/* SPDX-License-Identifier: MIT */
#ifndef XCC_XMEM_H
#define XCC_XMEM_H

#include <stddef.h>
#include <stdio.h>

/* Heap blocks and files that the compiler frees by hand (preprocessor and
 * pass temporaries) but that must not leak if diag_fatal() unwinds past them.
 * They are recorded in the current context and released by
 * xcc_ctx_release_resources(). Same contracts as malloc, calloc, realloc,
 * free, fopen and fclose; failures return NULL. A block must be freed through
 * xcc_free(), never free(). Memory that libc hands out (realpath) is not
 * covered and keeps using free(). */
void *xcc_malloc(size_t n);
void *xcc_calloc(size_t count, size_t size);
void *xcc_realloc(void *p, size_t n);
void xcc_free(void *p);

FILE *xcc_fopen(const char *path, const char *mode);
int xcc_fclose(FILE *f);

#endif /* XCC_XMEM_H */
