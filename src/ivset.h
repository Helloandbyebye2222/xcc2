/* SPDX-License-Identifier: MIT */
#ifndef XCC_IVSET_H
#define XCC_IVSET_H

/* Dynamic set of closed integer ranges, each tagged with an owner id.
 *
 * Ranges may overlap and may repeat across owners. Insert, remove and the
 * overlap query are O(log n) expected. The register allocator keeps one set
 * per physical register so "is this register free over that interval" no
 * longer scans every vreg. Nodes come from the arena and removed nodes are
 * recycled through a free list. */

typedef struct IvNode IvNode;

typedef struct {
    IvNode *root;
    IvNode *free_list;
    unsigned seed;
} IvSet;

void ivset_init(IvSet *s);

/* Add [start, end] for `owner`. The triple must not already be present. */
void ivset_insert(IvSet *s, int start, int end, int owner);

/* Remove the exact triple; returns 1 if it was present. */
int ivset_remove(IvSet *s, int start, int end, int owner);

/* 1 if some range with an owner other than `ignore` shares a point with
 * [start, end] (closed on both sides). Pass a negative `ignore` to skip no
 * owner. */
int ivset_overlaps(const IvSet *s, int start, int end, int ignore);

#endif
