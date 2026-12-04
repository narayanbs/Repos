
#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HEAP_SIZE 1024
#define CHUNK_SIZE 64
#define ALIGNMENT alignof(max_align_t)

#define ALIGN_UP(value, alignment) (((value) + (alignment) - 1) & ~((alignment) - 1))

typedef struct FreeNode {
  struct FreeNode *next;
} FreeNode;

typedef struct {
  uint8_t *buffer;
  size_t buffer_size;
  size_t chunk_size;
  size_t chunk_count;
  FreeNode *free_list;
} Pool;

alignas(max_align_t) static uint8_t backing_buffer[HEAP_SIZE];

static Pool pool = {0};
static size_t allocation_count = 0;

/* Initialize the pool and construct its free list. */
static void pool_init(Pool *pool, void *buffer, size_t buffer_size, size_t chunk_size) {
  assert(pool != NULL);
  assert(buffer != NULL);
  assert(chunk_size >= sizeof(FreeNode));

  chunk_size = ALIGN_UP(chunk_size, ALIGNMENT);

  assert(buffer_size >= chunk_size);

  pool->buffer = buffer;
  pool->buffer_size = buffer_size;
  pool->chunk_size = chunk_size;
  pool->chunk_count = buffer_size / chunk_size;
  pool->free_list = NULL;

  for (size_t i = 0; i < pool->chunk_count; ++i) {
    FreeNode *node = (FreeNode *)(pool->buffer + i * pool->chunk_size);

    node->next = pool->free_list;
    pool->free_list = node;
  }
}

/* Allocate one chunk from the pool. */
static void *pool_alloc(Pool *pool) {
  assert(pool != NULL);

  FreeNode *node = pool->free_list;

  if (node == NULL) {
    return NULL;
  }

  pool->free_list = node->next;
  ++allocation_count;

  return memset(node, 0, pool->chunk_size);
}

/* Return a chunk to the pool. */
static void pool_free(Pool *pool, void *ptr) {
  assert(pool != NULL);

  if (ptr == NULL) {
    return;
  }

  uintptr_t address = (uintptr_t)ptr;
  uintptr_t start = (uintptr_t)pool->buffer;
  uintptr_t end = start + pool->buffer_size;

  assert(address >= start && address < end);
  assert((address - start) % pool->chunk_size == 0);

  FreeNode *node = (FreeNode *)ptr;

  node->next = pool->free_list;
  pool->free_list = node;

  if (allocation_count > 0) {
    --allocation_count;
  }
}

int main(void) {
  pool_init(&pool, backing_buffer, sizeof(backing_buffer), CHUNK_SIZE);

  // Allocate six chunks.
  void *chunk_a = pool_alloc(&pool);
  void *chunk_b = pool_alloc(&pool);
  void *chunk_c = pool_alloc(&pool);
  void *chunk_d = pool_alloc(&pool);
  void *chunk_e = pool_alloc(&pool);
  void *chunk_f = pool_alloc(&pool);

  // Release four chunks.
  pool_free(&pool, chunk_f);
  pool_free(&pool, chunk_c);
  pool_free(&pool, chunk_b);
  pool_free(&pool, chunk_d);

  // Reallocate a previously freed chunk.
  void *chunk_g = pool_alloc(&pool);

  // Release another chunk and allocate it again.
  pool_free(&pool, chunk_a);
  void *chunk_h = pool_alloc(&pool);

  // Release all remaining allocated chunks.
  pool_free(&pool, chunk_e);
  pool_free(&pool, chunk_g);
  pool_free(&pool, chunk_h);

  printf("Outstanding allocations: %zu\n", allocation_count);

  return 0;
}
