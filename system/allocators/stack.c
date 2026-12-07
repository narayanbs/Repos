/*
 * stack allocator is similar to arena, in that we allocate a frame of the required size
 * and adjusting the appropriate offsets.
 * We can also unwind the stack and remove the current frame and make the previous frame active.
 * so we need to keep the offsets of the previous frame in memory when we create a new frame. For
 * this we use the header. The header stores the previous frame offset and the padding from the
 * current frame to the previous frame.
 * So when we free a frame, we just need to adjust the offsets to unwind the current one and make
 * the previous one active.
 *
 */
#include <assert.h>
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ALIGNMENT alignof(max_align_t)
#define ALIGN_UP(x, align) (((x) + ((align) - 1)) & ~((align) - 1))
#define ALIGN_DOWN(x, align) ((x) & ~((align) - 1))

#define HEAP_SIZE 512

alignas(max_align_t) static uint8_t heap[HEAP_SIZE];

typedef struct {
  uint8_t *buf;
  size_t length;
  size_t frame_start_offset;
  size_t frame_end_offset;
} Stack;

typedef struct {
  size_t prev_frame_start_offset;
} StackHeader;

static Stack stack = {0};

#define HEADER_SIZE ALIGN_UP(sizeof(StackHeader), ALIGNMENT)

void stack_init() {
  stack.buf = heap;
  stack.length = HEAP_SIZE;
  stack.frame_start_offset = 0;
  stack.frame_end_offset = 0;
}

void *stack_alloc(size_t size) {
  // Calculate aligned frame size.
  size_t newframesize = HEADER_SIZE + ALIGN_UP(size, ALIGNMENT);

  // No need to align the current pointer again.
  // Every previous frame ends at an aligned offset.
  size_t new_start_offset = stack.frame_end_offset;

  // Check available space.
  if (new_start_offset > stack.length || newframesize + new_start_offset > stack.length) {
    return NULL;
  }

  // Header at the beginning of the new frame.
  StackHeader *sh = (StackHeader *)(stack.buf + new_start_offset);

  // Save previous frame start offset.
  sh->prev_frame_start_offset = stack.frame_start_offset;

  // Update stack offsets.
  stack.frame_start_offset = new_start_offset;
  stack.frame_end_offset = new_start_offset + newframesize;

  printf("allocating: start offset %zu and end offset %zu\n", stack.frame_start_offset,
         stack.frame_end_offset);

  // Return payload, skipping header.
  return (void *)(stack.buf + new_start_offset + HEADER_SIZE);
}

void stack_free(void *ptr) {
  if (ptr == NULL) {
    return;
  }

  // Ensure we are freeing the current frame.
  void *expected_ptr = stack.buf + stack.frame_start_offset + HEADER_SIZE;

  assert(ptr == expected_ptr);

  // Retrieve current frame header.
  StackHeader *sh = (StackHeader *)((uint8_t *)ptr - HEADER_SIZE);

  // Restore previous frame.
  size_t current_start = stack.frame_start_offset;

  stack.frame_end_offset = current_start;
  stack.frame_start_offset = sh->prev_frame_start_offset;

  printf("freeing: start offset %zu and end offset %zu\n", stack.frame_start_offset,
         stack.frame_end_offset);
}

/* -------------------- Tests -------------------- */

int main(void) {
  stack_init();

  // Test 1: Allocate int.
  int *i = stack_alloc(sizeof(int));
  assert(i != NULL);

  *i = 42;
  printf("Test 1: int = %d\n", *i);

  // Test 2: Allocate double.
  double *d = stack_alloc(sizeof(double));
  assert(d != NULL);

  *d = 3.14159;
  printf("Test 2: double = %f\n", *d);

  // Test 3: Allocate struct.
  typedef struct {
    int x;
    float y;
    char name[16];
  } TestStruct;

  TestStruct *ts = stack_alloc(sizeof(TestStruct));
  assert(ts != NULL);

  ts->x = 123;
  ts->y = 4.56f;
  strcpy(ts->name, "StackAlloc");

  printf("Test 3: struct = { %d, %.2f, %s }\n", ts->x, ts->y, ts->name);

  // Test 4: Allocate array.
  int *arr = stack_alloc(sizeof(int) * 10);
  assert(arr != NULL);

  for (int j = 0; j < 10; j++) {
    arr[j] = j * j;
  }

  printf("Test 4: array = ");

  for (int j = 0; j < 10; j++) {
    printf("%d ", arr[j]);
  }

  printf("\n");

  // Test 5: Free array.
  stack_free(arr);

  // Test 6: Free struct.
  stack_free(ts);

  // Test 7: Free double.
  stack_free(d);

  // Test 8: Free int.
  stack_free(i);

  // Test 9: Reuse after freeing.
  char *text = stack_alloc(20);
  assert(text != NULL);

  strcpy(text, "Reused buffer!");
  printf("Test 9: text = %s\n", text);

  // Test 10: Allocate nearly full buffer.
  void *big_block = stack_alloc(500);
  assert(big_block == NULL);

  printf("All tests passed.\n");

  return 0;
}
