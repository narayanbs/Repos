#include <stddef.h>
#include <stdint.h>

#if !defined(__cplusplus)
#if (defined(_MSC_VER) && _MSC_VER < 1800) || (!defined(_MSC_VER) && !defined(__STDC_VERSION__))
#ifndef true
#define true (0 == 0)
#endif
#ifdef false
#define false (0 != 0)
#endif
typedef unsigned char bool;
#else
#include <stdbool.h>
#endif
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ALIGNMENT _Alignof(max_align_t)
#define ALIGN_UP(x, align) (((x) + ((align) - 1)) & ~((align) - 1))
#define ALIGN_DOWN(x, align) ((x) & ~((align) - 1))

#define HEAP_SIZE 1024

#define CHUNK_SIZE 64
#define CHUNK_ALIGNMENT ALIGNMENT

_Alignas(max_align_t) static uint8_t backing_buffer[HEAP_SIZE];

typedef struct Pool_Free_Node Pool_Free_Node;

struct Pool_Free_Node {
  Pool_Free_Node *next;
};

typedef struct {
  uint8_t *buf;
  size_t buf_len;
  size_t chunk_size;
  Pool_Free_Node *head;
} Pool;

static Pool p = {0};

static int counter = 0;

bool is_power_of_two(uintptr_t x) {
  return (x & (x - 1)) == 0;
}

void pool_free_all() {
  size_t chunk_count = p.buf_len / p.chunk_size;
  size_t i;
  for (i = 0; i < chunk_count; i++) {
    void *ptr = &p.buf[i * p.chunk_size];
    Pool_Free_Node *node = (Pool_Free_Node *)ptr;
    node->next = p.head;
    p.head = node;
  }
}

void pool_init() {
  size_t chunk_size = ALIGN_UP(CHUNK_SIZE, CHUNK_ALIGNMENT);

  assert(chunk_size >= sizeof(Pool_Free_Node) && "chunk size is too small");
  assert(HEAP_SIZE >= chunk_size && "backing buffer length is smaller than the chunk size");

  p.buf = backing_buffer;
  p.buf_len = HEAP_SIZE;
  p.chunk_size = chunk_size;
  p.head = NULL;

  pool_free_all();
}

void *pool_alloc() {
  printf("Alloc %d\n", ++counter);
  Pool_Free_Node *node = p.head;
  if (node == NULL) {
    assert(0 && "Pool allocator has no free memory");
    return NULL;
  }
  p.head = p.head->next;
  return memset(node, 0, p.chunk_size);
}

void pool_free(void *ptr) {
  printf("Free %d\n", counter--);
  Pool_Free_Node *node;
  void *start = p.buf;
  void *end = &p.buf[p.buf_len];

  if (ptr == NULL) {
    return;
  }

  if (!(start <= ptr && ptr <= end)) {
    assert(0 && "Memory is out of bounds of the buffer in this pool");
    return;
  }

  node = (Pool_Free_Node *)ptr;
  node->next = p.head;
  p.head = node;
}

int main(void) {
  void *a, *b, *c, *d, *e, *f;

  pool_init();

  a = pool_alloc();
  b = pool_alloc();
  c = pool_alloc();
  d = pool_alloc();
  e = pool_alloc();
  f = pool_alloc();

  pool_free(f);
  pool_free(c);
  pool_free(b);
  pool_free(d);

  d = pool_alloc();

  pool_free(a);

  a = pool_alloc();

  pool_free(e);
  pool_free(a);
  pool_free(d);

  return 0;
}
