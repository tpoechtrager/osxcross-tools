/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* tsearch, tfind, tdelete and twalk: an unbalanced binary search tree. A node starts with the pointer to its key,
   as the caller of tsearch expects; tdelete is Knuth's algorithm 6.2.2 D and returns the parent of the deleted
   node (the deleted root itself for the root, as the BSD libc of Darwin does). */
#include <search.h>
#include <stdlib.h>

struct node {
  const void* key;
  struct node *left, *right;
};

void* tsearch(const void* key, void** rootp, int (*cmp)(const void*, const void*)) {
  struct node** p = (struct node**)rootp;
  struct node* n;

  if (!p)
    return NULL;
  while (*p) {
    int c = cmp(key, (*p)->key);

    if (!c)
      return *p;
    p = c < 0 ? &(*p)->left : &(*p)->right;
  }
  if (!(n = malloc(sizeof *n)))
    return NULL;
  n->key = key;
  n->left = n->right = NULL;
  return *p = n;
}

void* tfind(const void* key, void* const* rootp, int (*cmp)(const void*, const void*)) {
  struct node* n = rootp ? *(struct node* const*)rootp : NULL;

  while (n) {
    int c = cmp(key, n->key);

    if (!c)
      return n;
    n = c < 0 ? n->left : n->right;
  }
  return NULL;
}

void* tdelete(const void* key, void** rootp, int (*cmp)(const void*, const void*)) {
  struct node** p = (struct node**)rootp;
  struct node *parent, *q, *r;
  int c;

  if (!p || !*p)
    return NULL;
  parent = *p;
  while ((c = cmp(key, (*p)->key))) {
    parent = *p;
    p = c < 0 ? &(*p)->left : &(*p)->right;
    if (!*p)
      return NULL;
  }
  r = (*p)->right;
  if (!(q = (*p)->left))
    q = r;
  else if (r) {
    if (!r->left) {
      r->left = q;
      q = r;
    } else {
      for (q = r->left; q->left; q = r->left)
        r = q;
      r->left = q->right;
      q->left = (*p)->left;
      q->right = (*p)->right;
    }
  }
  free(*p);
  *p = q;
  return parent;
}

static void walk(const struct node* n, void (*action)(const void*, VISIT, int), int level) {
  if (!n->left && !n->right) {
    action(n, leaf, level);
    return;
  }
  action(n, preorder, level);
  if (n->left)
    walk(n->left, action, level + 1);
  action(n, postorder, level);
  if (n->right)
    walk(n->right, action, level + 1);
  action(n, endorder, level);
}

void twalk(const void* root, void (*action)(const void*, VISIT, int)) {
  if (root && action)
    walk(root, action, 0);
}
