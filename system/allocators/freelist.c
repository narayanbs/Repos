#include <assert.h>
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HEAP_SIZE (1024 * 64)  // 64 KB memory pool
#define ALIGNMENT alignof(max_align_t)
#define ALIGN_UP(x, align) (((x) + ((align) - 1)) & ~((align) - 1))
#define ALIGN_DOWN(x, align) ((x) & ~((align) - 1))

alignas(max_align_t) static uint8_t heap[HEAP_SIZE];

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

// Payload address=Header address+HEADER_SIZE
// For the payload to be aligned, you need: HEADER_SIZE mod ALIGNMENT=0
#define HEADER_SIZE ALIGN_UP(sizeof(block_header_t), ALIGNMENT)
// After the footer, if create another block, for the next header to be properly aligned, you need:
#define FOOTER_SIZE ALIGN_UP(sizeof(block_footer_t), ALIGNMENT)

#define MIN_BLOCK_SIZE ALIGN_UP(16, ALIGNMENT)

static block_header_t* free_list_head = NULL;
static int initialized = 0;

// Helper to get the footer pointer for a given block header
block_footer_t* get_footer(block_header_t* block) {
  return (block_footer_t*)((uint8_t*)block + HEADER_SIZE + block->size);
}

// Initialize the memory pool
void mem_init(void) {
  if (initialized) return;

  size_t usable = HEAP_SIZE - HEADER_SIZE - FOOTER_SIZE;

  // The entire heap starts as one large free block
  free_list_head = (block_header_t*)heap;
  free_list_head->size = ALIGN_DOWN(usable, ALIGNMENT);
  free_list_head->is_free = 1;
  free_list_head->next = NULL;
  free_list_head->prev = NULL;

  block_footer_t* footer = get_footer(free_list_head);
  footer->size = free_list_head->size;
  footer->is_free = 1;

  initialized = 1;
}

// Reset allocator state between unit tests
void mem_reset_for_test(void) {
  memset(heap, 0, sizeof(heap));
  free_list_head = NULL;
  initialized = 0;
  mem_init();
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

  if (size == 0 || size > SIZE_MAX - (ALIGNMENT - 1)) return NULL;

  size = ALIGN_UP(size, ALIGNMENT);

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
  size_t min_split_overhead = HEADER_SIZE + FOOTER_SIZE + ALIGN_UP(MIN_BLOCK_SIZE, ALIGNMENT);

  // Check if the remaining space is large enough to split
  if (remaining_size >= min_split_overhead) {
    size_t new_payload_size = ALIGN_DOWN(remaining_size - HEADER_SIZE - FOOTER_SIZE, ALIGNMENT);
    best_fit->size = best_fit->size - (HEADER_SIZE + FOOTER_SIZE + new_payload_size);

    // Update allocated block footer
    block_footer_t* best_footer = get_footer(best_fit);
    best_footer->size = best_fit->size;
    best_footer->is_free = 0;

    // Setup new free block from the leftover space
    block_header_t* new_block = (block_header_t*)((uint8_t*)best_footer + FOOTER_SIZE);
    new_block->size = new_payload_size;
    new_block->is_free = 1;

    // Update new free block footer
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

  // 1. Check Backward Coalescing (using previous physical block's footer)
  if ((uint8_t*)block > heap_start) {
    block_footer_t* prev_footer = (block_footer_t*)((uint8_t*)block - FOOTER_SIZE);
    if (prev_footer->is_free) {
      block_header_t* prev_block =
          (block_header_t*)((uint8_t*)prev_footer - HEADER_SIZE - prev_footer->size);

      remove_from_free_list(prev_block);
      prev_block->size += HEADER_SIZE + FOOTER_SIZE + block_size;

      block = prev_block;
      block_size = block->size;
    }
  }

  // 2. Check Forward Coalescing (using next physical block's header)
  block_header_t* next_block =
      (block_header_t*)((uint8_t*)block + HEADER_SIZE + block_size + FOOTER_SIZE);
  if ((uint8_t*)next_block < heap_end && next_block->is_free) {
    remove_from_free_list(next_block);
    block_size += HEADER_SIZE + FOOTER_SIZE + next_block->size;
    block->size = block_size;
  }

  // 3. Update footer for the final merged (or standalone) block and return to free list
  block_footer_t* footer = get_footer(block);
  footer->size = block_size;
  footer->is_free = 1;

  add_to_free_list(block);
}

// --- Test Helpers & Unit Tests ---

static int is_aligned_ptr(void* ptr, size_t align) {
  return ((uintptr_t)ptr % align) == 0;
}

static size_t count_free_blocks(void) {
  size_t count = 0;
  block_header_t* curr = free_list_head;
  while (curr != NULL) {
    assert(curr->is_free == 1);
    count++;
    curr = curr->next;
  }
  return count;
}

static void test_alignment_and_splitting(void) {
  mem_reset_for_test();

  size_t initial_free_size = free_list_head->size;
  void* p = mem_alloc(1);  // Rounds up to ALIGNMENT
  assert(p != NULL);
  assert(is_aligned_ptr(p, ALIGNMENT));

  block_header_t* hdr = (block_header_t*)((uint8_t*)p - HEADER_SIZE);
  block_footer_t* ftr = get_footer(hdr);
  assert(hdr->is_free == 0);
  assert(ftr->is_free == 0);
  assert(hdr->size == ALIGN_UP(1, ALIGNMENT));
  assert(ftr->size == hdr->size);

  // Verify the remainder was split into a free block
  assert(count_free_blocks() == 1);
  assert(free_list_head->size < initial_free_size);
}

static void test_no_split_small_remainder(void) {
  mem_reset_for_test();

  // Allocate a block, then create a small free hole right before a guard block
  void* a = mem_alloc(128);
  void* b = mem_alloc(128);
  void* guard = mem_alloc(64);
  assert(a && b && guard);

  // Free 'a' and 'b' so they coalesce into one free block before 'guard'
  mem_free(a);
  mem_free(b);

  block_header_t* hole_hdr = (block_header_t*)((uint8_t*)a - HEADER_SIZE);
  size_t hole_size = hole_hdr->size;
  size_t min_split_overhead = HEADER_SIZE + FOOTER_SIZE + MIN_BLOCK_SIZE;

  // Request a size that leaves a remainder smaller than min_split_overhead
  size_t req = hole_size - (min_split_overhead - ALIGNMENT);
  void* c = mem_alloc(req);
  assert(c == a);

  block_header_t* c_hdr = (block_header_t*)((uint8_t*)c - HEADER_SIZE);
  block_footer_t* c_ftr = get_footer(c_hdr);
  assert(c_hdr->size == hole_size);  // Whole block taken, no split
  assert(c_ftr->size == hole_size);
  assert(c_ftr->is_free == 0);
}

static void test_best_fit_selection(void) {
  mem_reset_for_test();

  // Create three separate free holes separated by allocated guards:
  // hole1: 256 bytes, hole2: 64 bytes, hole3: 128 bytes
  void* h1 = mem_alloc(256);
  void* g1 = mem_alloc(32);
  void* h2 = mem_alloc(64);
  void* g2 = mem_alloc(32);
  void* h3 = mem_alloc(128);
  void* g3 = mem_alloc(32);
  assert(h1 && g1 && h2 && g2 && h3 && g3);

  mem_free(h1);
  mem_free(h2);
  mem_free(h3);
  // 3 freed holes + 1 remaining large tail block at the end of the heap
  assert(count_free_blocks() == 4);

  // Requesting 64 bytes should pick h2 (exact/smallest fit), not h1 or h3
  void* picked = mem_alloc(64);
  assert(picked == h2);
  assert(count_free_blocks() == 3);

  // Clean up remaining allocated blocks
  mem_free(g1);
  mem_free(g2);
  mem_free(g3);
}

static void test_coalescing_directions(void) {
  mem_reset_for_test();

  size_t total_free = free_list_head->size;

  void* p1 = mem_alloc(96);
  void* p2 = mem_alloc(96);
  void* p3 = mem_alloc(96);
  void* p4 = mem_alloc(96);
  assert(p1 && p2 && p3 && p4);

  // 1. Forward coalescing: free p2 first, then free p1 (p1 merges forward into p2)
  mem_free(p2);
  mem_free(p1);
  block_header_t* p1_hdr = (block_header_t*)((uint8_t*)p1 - HEADER_SIZE);
  assert(p1_hdr->is_free == 1);
  assert(p1_hdr->size > ALIGN_UP(96, ALIGNMENT) * 2);

  // 2. Backward coalescing: p1..p2 is free, p3 is allocated, p4 is allocated;
  // free p4, then free p3 (p3 merges backward into p4, then forward with trailing heap)
  mem_free(p4);
  mem_free(p3);

  // 3. Bidirectional coalescing: p1..p2 is free on the left, p3..p4+tail is free on the right;
  // allocate a middle block, free it, and verify everything merges back to initial free size
  mem_reset_for_test();
  void* a = mem_alloc(128);
  void* b = mem_alloc(128);
  void* c = mem_alloc(128);
  mem_free(a);
  mem_free(c);
  mem_free(b);

  assert(count_free_blocks() == 1);
  assert(free_list_head->size == total_free);
  assert(get_footer(free_list_head)->size == total_free);
  assert(get_footer(free_list_head)->is_free == 1);
}

int main(void) {
  test_alignment_and_splitting();
  test_no_split_small_remainder();
  test_best_fit_selection();
  test_coalescing_directions();

  printf("All allocator unit tests passed!\n");
  return 0;
}
