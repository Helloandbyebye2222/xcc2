/* SPDX-License-Identifier: MIT */
#include "ivset.h"
#include "arena.h"

struct IvNode {
    int start, end, owner;
    int max_end;            /* largest end in this subtree */
    unsigned prio;
    IvNode *left, *right;
};

void ivset_init(IvSet *s)
{
    s->root = NULL;
    s->free_list = NULL;
    s->seed = 2463534242u;
}

static unsigned next_prio(IvSet *s)
{
    unsigned x = s->seed;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->seed = x;
    return x;
}

static int key_cmp(int s1, int e1, int o1, const IvNode *n)
{
    if (s1 != n->start)
        return s1 < n->start ? -1 : 1;
    if (e1 != n->end)
        return e1 < n->end ? -1 : 1;
    if (o1 != n->owner)
        return o1 < n->owner ? -1 : 1;
    return 0;
}

static void update(IvNode *n)
{
    n->max_end = n->end;
    if (n->left && n->left->max_end > n->max_end)
        n->max_end = n->left->max_end;
    if (n->right && n->right->max_end > n->max_end)
        n->max_end = n->right->max_end;
}

static IvNode *rotate_right(IvNode *n)
{
    IvNode *l = n->left;

    n->left = l->right;
    l->right = n;
    update(n);
    update(l);
    return l;
}

static IvNode *rotate_left(IvNode *n)
{
    IvNode *r = n->right;

    n->right = r->left;
    r->left = n;
    update(n);
    update(r);
    return r;
}

static IvNode *insert_node(IvNode *n, IvNode *item)
{
    if (!n) {
        update(item);
        return item;
    }
    if (key_cmp(item->start, item->end, item->owner, n) < 0) {
        n->left = insert_node(n->left, item);
        if (n->left->prio > n->prio)
            n = rotate_right(n);
    } else {
        n->right = insert_node(n->right, item);
        if (n->right->prio > n->prio)
            n = rotate_left(n);
    }
    update(n);
    return n;
}

void ivset_insert(IvSet *s, int start, int end, int owner)
{
    IvNode *n = s->free_list;

    if (n)
        s->free_list = n->left;
    else
        n = arena_alloc(sizeof(*n));
    n->start = start;
    n->end = end;
    n->owner = owner;
    n->prio = next_prio(s);
    n->left = n->right = NULL;
    s->root = insert_node(s->root, n);
}

/* Merge two treaps whose keys are already ordered (all of a before b). */
static IvNode *merge(IvNode *a, IvNode *b)
{
    if (!a)
        return b;
    if (!b)
        return a;
    if (a->prio > b->prio) {
        a->right = merge(a->right, b);
        update(a);
        return a;
    }
    b->left = merge(a, b->left);
    update(b);
    return b;
}

static IvNode *remove_node(IvSet *s, IvNode *n, int start, int end,
                           int owner, int *found)
{
    int c;

    if (!n)
        return NULL;
    c = key_cmp(start, end, owner, n);
    if (c < 0) {
        n->left = remove_node(s, n->left, start, end, owner, found);
    } else if (c > 0) {
        n->right = remove_node(s, n->right, start, end, owner, found);
    } else {
        IvNode *m = merge(n->left, n->right);

        n->left = s->free_list;
        s->free_list = n;
        *found = 1;
        return m;
    }
    update(n);
    return n;
}

int ivset_remove(IvSet *s, int start, int end, int owner)
{
    int found = 0;

    s->root = remove_node(s, s->root, start, end, owner, &found);
    return found;
}

static int overlaps(const IvNode *n, int start, int end, int ignore)
{
    while (n) {
        if (n->max_end < start)
            return 0;
        if (n->left && n->left->max_end >= start &&
            overlaps(n->left, start, end, ignore))
            return 1;
        if (n->start > end)
            return 0;
        if (n->end >= start && n->owner != ignore)
            return 1;
        n = n->right;
    }
    return 0;
}

int ivset_overlaps(const IvSet *s, int start, int end, int ignore)
{
    return overlaps(s->root, start, end, ignore);
}
