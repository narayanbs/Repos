#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HEAP_SIZE (1024 * 64)  // 64 KB memory pool

_Alignas(max_align_t) static uint8_t heap[HEAP_SIZE];

// Block header metadata
typedef struct block_header {
  size_t size;                // Size of the payload block
  int is_free;                // 1 if free, 0 if allocated
  struct block_header* next;  // Next free block in explicit list
  struct block_header* prev;  // Previous free block in explicit list
} block_header_t;

// Block footer metadata (used for backward coalescing)
typedef struct block_footer {
  size_t size;
  int is_free;
} block_footer_t;

#define HEADER_SIZE sizeof(block_header_t)
#define FOOTER_SIZE sizeof(block_footer_t)
#define MIN_BLOCK_SIZE 16

static block_header_t* free_list_head = NULL;
static int initialized = 0;

// Helper to get the footer pointer for a given block header
block_footer_t* get_footer(block_header_t* block) {
  return (block_footer_t*)((uint8_t*)block + HEADER_SIZE + block->size);
}

// Initialize the memory pool
void mem_init() {
  if (initialized) return;

  // The entire heap starts as one large free block
  free_list_head = (block_header_t*)heap;
  free_list_head->size = HEAP_SIZE - HEADER_SIZE - FOOTER_SIZE;
  free_list_head->is_free = 1;
  free_list_head->next = NULL;
  free_list_head->prev = NULL;

  block_footer_t* footer = get_footer(free_list_head);
  footer->size = free_list_head->size;
  footer->is_free = 1;

  initialized = 1;
}

// Remove a block from the explicit free list
void remove_from_free_list(block_header_t* block) {
  if (block->prev) {
    block->prev->next = block->next;
  } else {
    free_list_head = block->next;
  }
  if (block->next) {
    block->next->prev = block->prev;
  }
  block->prev = NULL;
  block->next = NULL;
}

// Add a block to the front of the explicit free list
void add_to_free_list(block_header_t* block) {
  block->is_free = 1;
  block->prev = NULL;
  block->next = free_list_head;
  if (free_list_head) {
    free_list_head->prev = block;
  }
  free_list_head = block;
}

// Allocate memory using a Best-Fit search strategy
void* mem_alloc(size_t size) {
  if (!initialized) mem_init();

  // Align requested size to 8 bytes
  // size = (size + align - 1) & ~(align - 1)
  size = (size + 7) & ~7;
  if (size == 0) return NULL;

  block_header_t* current = free_list_head;
  block_header_t* best_fit = NULL;

  // Traverse the free list to find the Best-Fit block
  while (current != NULL) {
    if (current->is_free && current->size >= size) {
      if (best_fit == NULL || current->size < best_fit->size) {
        best_fit = current;
        // If we find an exact match, we can stop searching immediately
        if (current->size == size) break;
      }
    }
    current = current->next;
  }

  // If no suitable block was found, out of memory
  if (best_fit == NULL) return NULL;

  size_t remaining_size = best_fit->size - size;

  // Check if the remaining space is large enough to split
  if (remaining_size >= HEADER_SIZE + MIN_BLOCK_SIZE + FOOTER_SIZE) {
    best_fit->size = size;

    // Update footer
    block_footer_t* best_footer = get_footer(best_fit);
    best_footer->size = best_fit->size;
    best_footer->is_free = 0;  // Will be marked allocated
                               //
    // Setup new free block from the leftover space
    block_header_t* new_block =
        (block_header_t*)((uint8_t*)best_fit + HEADER_SIZE + size + FOOTER_SIZE);
    new_block->size = remaining_size - HEADER_SIZE - FOOTER_SIZE;
    new_block->is_free = 1;

    // Update footer
    block_footer_t* new_footer = get_footer(new_block);
    new_footer->size = new_block->size;
    new_footer->is_free = 1;

    remove_from_free_list(best_fit);
    add_to_free_list(new_block);
  } else {
    // Do not split; allocate the whole block
    block_footer_t* footer = get_footer(best_fit);
    footer->size = best_fit->size;
    footer->is_free = 0;
    remove_from_free_list(best_fit);
  }

  best_fit->is_free = 0;
  return (void*)((uint8_t*)best_fit + HEADER_SIZE);
}

// Free allocated memory with bidirectional coalescing
void mem_free(void* ptr) {
  if (!ptr) return;

  block_header_t* block = (block_header_t*)((uint8_t*)ptr - HEADER_SIZE);
  assert(!block->is_free && "Double free or invalid pointer detected");

  uint8_t* heap_start = heap;
  uint8_t* heap_end = heap + HEAP_SIZE;

  size_t block_size = block->size;
  int coalesced = 0;

  // 1. Check Backward Coalescing (using previous physical block's footer)
  if ((uint8_t*)block > heap_start) {
    block_footer_t* prev_footer = (block_footer_t*)((uint8_t*)block - FOOTER_SIZE);
    if (prev_footer->is_free) {
      block_header_t* prev_block =
          (block_header_t*)((uint8_t*)prev_footer - HEADER_SIZE - prev_footer->size);

      // Remove previous block from free list, merge current into it
      remove_from_free_list(prev_block);
      prev_block->size += HEADER_SIZE + FOOTER_SIZE + block_size;

      block = prev_block;  // The new merged block starts at prev_block
      block_size = block->size;
      coalesced = 1;
    }
  }

  // 2. Check Forward Coalescing (using next physical block's header)
  block_header_t* next_block =
      (block_header_t*)((uint8_t*)block + HEADER_SIZE + block_size + FOOTER_SIZE);
  if ((uint8_t*)next_block < heap_end && next_block->is_free) {
    remove_from_free_list(next_block);
    block_size += HEADER_SIZE + FOOTER_SIZE + next_block->size;
    block->size = block_size;
    coalesced = 1;
  }

  // Update footer for the final merged (or standalone) block
  block_footer_t* footer = get_footer(block);
  footer->size = block_size;
  footer->is_free = 1;

  // Add the resulting block to the free list
  add_to_free_list(block);
}

// Helper function to print heap layout and block status
void mem_print_stats() {
  block_header_t* current = (block_header_t*)heap;
  uint8_t* heap_end = heap + HEAP_SIZE;
  int i = 0;

  printf("\n--- Heap Status (Best-Fit & Bidirectional) ---\n");
  while ((uint8_t*)current < heap_end) {
    block_footer_t* footer = get_footer(current);
    printf("Block %d: addr=%p, payload_size=%zu, status=%s\n", i++, (void*)current, current->size,
           current->is_free ? "FREE" : "ALLOCATED");
    current = (block_header_t*)((uint8_t*)footer + FOOTER_SIZE);
  }
  printf("--------------------------------------------\n\n");
}

int main() {
  mem_init();

  printf("1. Allocating three blocks (p1, p2, p3)...\n");
  void* p1 = mem_alloc(100);
  void* p2 = mem_alloc(200);
  void* p3 = mem_alloc(300);
  mem_print_stats();

  printf("2. Freeing p1 and p3 (leaving p2 allocated in the middle)...\n");
  mem_free(p1);
  mem_free(p3);
  mem_print_stats();

  printf(
      "3. Freeing p2. This should trigger bidirectional coalescing and merge everything back into "
      "one large free block...\n");
  mem_free(p2);
  mem_print_stats();

  return 0;
}
