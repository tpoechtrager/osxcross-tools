/* hcreate, hsearch, hdestroy, lfind, lsearch, insque, remque and the red-black trees of <sys/rbtree.h>. The exit
   code is the line of the first failed check. */
#include <search.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<sys/rbtree.h>)
#include <sys/rbtree.h>
#endif

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static int cmp_int(const void* a, const void* b) {
  return *(const int*)a - *(const int*)b;
}

struct elem {
  struct elem *next, *prev;
  int v;
};

#if __has_include(<sys/rbtree.h>)
struct node {
  rb_node_t rb;
  int key;
};

static int cmp_nodes(void* ctx, const void* a, const void* b) {
  CHECK(ctx == (void*)&cmp_int);
  int x = ((const struct node*)a)->key, y = ((const struct node*)b)->key;
  return x < y ? -1 : x > y;
}

static int cmp_key(void* ctx, const void* a, const void* key) {
  int x = ((const struct node*)a)->key, y = *(const int*)key;
  return x < y ? -1 : x > y;
}

static const rb_tree_ops_t ops = {cmp_nodes, cmp_key, offsetof(struct node, rb), (void*)&cmp_int};

static int key_of(void* n) {
  return n ? ((struct node*)n)->key : -1;
}

static void trees(void) {
  static struct node nodes[500];
  rb_tree_t t;

  rb_tree_init(&t, &ops);
  CHECK(rb_tree_count(&t) == 0 && !RB_TREE_MIN(&t) && !RB_TREE_MAX(&t));

  for (int i = 0; i < 500; i++) {
    nodes[i].key = (i * 137) % 500 * 2; /* 0, 2, ..., 998 */
    CHECK(rb_tree_insert_node(&t, &nodes[i]) == &nodes[i]);
  }

  struct node again = {.key = 10};
  CHECK(key_of(rb_tree_insert_node(&t, &again)) == 10 && rb_tree_count(&t) == 500);
  CHECK(key_of(RB_TREE_MIN(&t)) == 0 && key_of(RB_TREE_MAX(&t)) == 998);

  int k = 7;
  CHECK(!rb_tree_find_node(&t, &k));
  CHECK(key_of(rb_tree_find_node_geq(&t, &k)) == 8 && key_of(rb_tree_find_node_leq(&t, &k)) == 6);
  k = 999;
  CHECK(!rb_tree_find_node_geq(&t, &k) && key_of(rb_tree_find_node_leq(&t, &k)) == 998);

  struct node* n;
  int want = 0;
  RB_TREE_FOREACH(n, &t) {
    CHECK(n->key == want);
    want += 2;
  }
  CHECK(want == 1000);
  RB_TREE_FOREACH_REVERSE(n, &t) {
    want -= 2;
    CHECK(n->key == want);
  }
  CHECK(want == 0);

  /* As on macOS 26, LEFT goes to smaller keys, and starting from no node in a direction gives the far end of the
     other one. */
  CHECK(key_of(rb_tree_iterate(&t, NULL, RB_DIR_LEFT)) == 998 && key_of(rb_tree_iterate(&t, NULL, RB_DIR_RIGHT)) == 0);
  k = 500;
  void* mid = rb_tree_find_node(&t, &k);
  CHECK(key_of(rb_tree_iterate(&t, mid, RB_DIR_LEFT)) == 498 && key_of(rb_tree_iterate(&t, mid, RB_DIR_RIGHT)) == 502);

  for (int i = 0; i < 500; i += 2)
    rb_tree_remove_node(&t, &nodes[i]);
  CHECK(rb_tree_count(&t) == 250);
  int count = 0, last = -1;
  RB_TREE_FOREACH(n, &t) {
    CHECK(n->key > last);
    last = n->key;
    count++;
  }
  CHECK(count == 250);
}
#endif

int main(void) {
  ENTRY e = {(char*)"a", 0};
  CHECK(!hsearch(e, FIND)); /* without a table; macOS crashes here */
  CHECK(hcreate(4));

  for (int i = 0; i < 100; i++) {
    char key[12] = "k";
    key[1] = '0' + i / 10;
    key[2] = '0' + i % 10;
    ENTRY n = {strdup(key), (void*)(long)i};
    CHECK(hsearch(n, ENTER));
  }

  ENTRY q = {(char*)"k42", 0};
  ENTRY* r = hsearch(q, FIND);
  CHECK(r && r->data == (void*)42L);
  q.data = (void*)7L;
  CHECK(hsearch(q, ENTER) == r && r->data == (void*)42L);
  q.key = (char*)"missing";
  CHECK(!hsearch(q, FIND));
  hdestroy();
  CHECK(hcreate(10));
  CHECK(!hsearch((ENTRY){(char*)"k42", 0}, FIND));
  hdestroy();

  int table[10] = {5, 3, 9};
  size_t n = 3;
  int key = 9;
  CHECK(lfind(&key, table, &n, sizeof(int), cmp_int) == &table[2] && n == 3);
  CHECK(lsearch(&key, table, &n, sizeof(int), cmp_int) == &table[2] && n == 3);
  key = 4;
  CHECK(!lfind(&key, table, &n, sizeof(int), cmp_int));
  CHECK(lsearch(&key, table, &n, sizeof(int), cmp_int) == &table[3] && n == 4 && table[3] == 4);

  struct elem a = {0}, b = {0}, c = {0};
  insque(&a, NULL);
  CHECK(!a.next && !a.prev);
  insque(&b, &a);
  insque(&c, &a);
  CHECK(a.next == &c && c.next == &b && b.prev == &c && c.prev == &a);
  remque(&c);
  CHECK(a.next == &b && b.prev == &a);

#if __has_include(<sys/rbtree.h>)
  trees();
#endif
  return 0;
}
