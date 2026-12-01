/*
 * Arena allocator
 *
 * buffer of memory aligned to the given boundary
 * start_frame_offset and end_frame_offset hold the start and end distances of the current frame
 * from the beginning of the arena block
 *
 * when a new request for allocation is made, we make sure that a new frame that is properly aligned
 * is created. We adjust the offsets to the newly created frame distances.
 *
 * When a request for resize is made, we check for the following conditions
 *
 * 1. If the pointer does not point to an existing frame we create a new frame with the given new
 * size
 * 2. If the pointer points to an existing frame
 *  a) then if it is the current frame, we just need to adjust the offset distances to the new size
 *  b) else we create a new frame with the new size and  copy the contents of the frame we need to
 * resize
 *
 * Compile
 * clang arena.c -Wall -Wextra -pedantic -fsanitize=address -fsanitize=undefined -o arena
 *
 */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ALIGNMENT _Alignof(max_align_t)
#define ALIGN_UP(x, align) (((x) + ((align) - 1)) & ~((align) - 1))
#define ALIGN_DOWN(x, align) ((x) & ~((align) - 1))

#define BUF_SIZE 256
_Alignas(max_align_t) static uint8_t backing_buffer[BUF_SIZE];

static int initialized = 0;

typedef struct {
  uint8_t *buf;
  size_t buf_len;
  size_t start_frame_offset;
  size_t end_frame_offset;
} Arena;

static Arena arena = {0};

void arena_init() {
  if (initialized) return;
  memset(backing_buffer, 0, BUF_SIZE);
  arena.buf = backing_buffer;
  arena.buf_len = ALIGN_DOWN(BUF_SIZE, ALIGNMENT);
  arena.start_frame_offset = 0;
  arena.end_frame_offset = 0;
  initialized = 1;
}

void arena_free_all() {
  arena.start_frame_offset = 0;
  arena.end_frame_offset = 0;
  memset(backing_buffer, 0, BUF_SIZE);
}

bool is_power_of_two(uintptr_t x) {
  return (x & (x - 1)) == 0;
}

void *arena_alloc(size_t size) {
  if (size == 0) return NULL;

  if (!initialized) arena_init();

  uint8_t *curr_ptr = arena.buf + arena.end_frame_offset;
  uintptr_t aligned_ptr_addr = ALIGN_UP((uintptr_t)curr_ptr, ALIGNMENT);
  uintptr_t offset = aligned_ptr_addr - (uintptr_t)arena.buf;

  if (offset + size <= arena.buf_len) {
    void *ptr = &arena.buf[offset];
    arena.start_frame_offset = offset;
    arena.end_frame_offset = offset + size;

    memset(ptr, 0, size);
    return ptr;
  }
  return NULL;
}

void *arena_resize(void *old_memory, size_t old_size, size_t new_size) {
  uint8_t *old_mem = (uint8_t *)old_memory;

  // return a new arena frame in case the pointer is NULL or size is zero
  if (old_mem == NULL || old_size == 0) {
    return arena_alloc(new_size);
  }
  // else check if the pointer is within limits of the arena
  else if (arena.buf <= old_mem && old_mem < arena.buf + arena.buf_len) {
    // if the pointer points to the latest frame then
    // resize it
    if (arena.buf + arena.start_frame_offset == old_mem) {
      if (new_size > old_size) {
        memset(&arena.buf[arena.end_frame_offset], 0, new_size - old_size);
      }
      arena.end_frame_offset = arena.start_frame_offset + new_size;
      return old_memory;
    } else {
      // else if pointer points to another frame then
      // create a new frame and copy the contents to it.
      void *new_memory = arena_alloc(new_size);
      size_t copy_size = old_size < new_size ? old_size : new_size;
      memmove(new_memory, old_memory, copy_size);
      return new_memory;
    }
  } else {
    // Cannot resize the arena
    assert(0 && "Memory is out of bounds of the buffer in this arena");
    return NULL;
  }
}

// Extra Features
typedef struct Temp_Arena_Memory Temp_Arena_Memory;

struct Temp_Arena_Memory {
  Arena *arena;
  size_t prev_offset;
  size_t curr_offset;
};

Temp_Arena_Memory temp_arena_memory_begin(Arena *a) {
  Temp_Arena_Memory temp;
  temp.arena = a;
  temp.prev_offset = a->start_frame_offset;
  temp.curr_offset = a->end_frame_offset;
  return temp;
}

void temp_arena_memory_end(Temp_Arena_Memory temp) {
  temp.arena->start_frame_offset = temp.prev_offset;
  temp.arena->end_frame_offset = temp.curr_offset;
}

/*
 * main function
 */
int main(void) {
  arena_init();

  for (int i = 0; i < 1; i++) {
    int *x;
    float *f;
    char *str;

    // Reset all arena offsets for each loop
    arena_free_all();

    x = (int *)arena_alloc(sizeof(int));
    f = (float *)arena_alloc(sizeof(float));
    str = arena_alloc(10);

    *x = 123;
    *f = 987;
    memmove(str, "Hellope", 7);

    printf("%p: %d\n", (void *)x, *x);
    printf("%p: %f\n", (void *)f, *f);
    printf("%p: %s\n", (void *)str, str);

    str = arena_resize(str, 10, 16);
    memmove(str + 7, " world!", 7);
    printf("%p: %s\n", (void *)str, str);
  }

  arena_free_all();

  return 0;
}
