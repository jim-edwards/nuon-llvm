/*
 * Linked lists: building, walking, reversing and merging nodes from a pool.
 * Pointer chasing and stores through pointers.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT d62eb755 */

struct node {
  struct node *next;
  s32 key;
  u32 payload;
};

#define POOL 512
static struct node pool[POOL];

void perf_setup(void) {}

static struct node *build(int n, u32 seed)
{
  struct node *head = 0;
  int i;
  for (i = 0; i < n; i++) {
    struct node *p = &pool[(i * 37 + 11) % POOL];
    seed = seed * 1103515245u + 12345u;
    p->key = (s32)(seed >> 20) - 2048;
    p->payload = seed;
    p->next = head;
    head = p;
  }
  return head;
}

static struct node *reverse(struct node *p)
{
  struct node *r = 0;
  while (p) {
    struct node *n = p->next;
    p->next = r;
    r = p;
    p = n;
  }
  return r;
}

static struct node *merge(struct node *a, struct node *b)
{
  struct node head, *t = &head;
  while (a && b) {
    if (a->key <= b->key) {
      t->next = a;
      a = a->next;
    } else {
      t->next = b;
      b = b->next;
    }
    t = t->next;
  }
  t->next = a ? a : b;
  return head.next;
}

static struct node *msort(struct node *p)
{
  struct node *slow, *fast, *b;
  if (!p || !p->next)
    return p;
  slow = p;
  fast = p->next;
  while (fast && fast->next) {
    slow = slow->next;
    fast = fast->next->next;
  }
  b = slow->next;
  slow->next = 0;
  return merge(msort(p), msort(b));
}

static u32 walk(const struct node *p)
{
  u32 h = HASH0;
  while (p) {
    MIX(h, p->key);
    h += p->payload >> 24;
    p = p->next;
  }
  return h;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  struct node *l = build(POOL, 1);
  MIX(h, walk(l));
  l = reverse(l);
  MIX(h, walk(l));
  l = msort(l);
  MIX(h, walk(l));
  l = reverse(l);
  MIX(h, walk(l));
  return h;
}
