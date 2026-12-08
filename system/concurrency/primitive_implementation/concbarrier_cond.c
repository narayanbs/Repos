#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#define NUM_THREADS 4
#define NUM_STEPS 3

typedef struct {
  pthread_mutex_t mutex;
  pthread_cond_t cond;
  int count;           // Threads currently waiting in this cycle
  int n_threads;       // Total threads required at the barrier
  unsigned int cycle;  // Increments each time the barrier trips
} barrier_t;

typedef struct {
  int tid;
  barrier_t *barrier;
} worker_arg_t;

int barrier_init(barrier_t *b, int n_threads) {
  if (n_threads <= 0) return -1;
  b->count = 0;
  b->n_threads = n_threads;
  b->cycle = 0;

  if (pthread_mutex_init(&b->mutex, NULL) != 0) return -1;
  if (pthread_cond_init(&b->cond, NULL) != 0) {
    pthread_mutex_destroy(&b->mutex);
    return -1;
  }
  return 0;
}

void barrier_wait(barrier_t *b) {
  pthread_mutex_lock(&b->mutex);

  unsigned int my_cycle = b->cycle;
  b->count++;

  if (b->count == b->n_threads) {
    // Last thread to arrive resets count, advances cycle, and wakes everyone
    b->count = 0;
    b->cycle++;
    pthread_cond_broadcast(&b->cond);
  } else {
    // Loop guard protects against spurious wakeups and cycle changes
    while (b->cycle == my_cycle) {
      pthread_cond_wait(&b->cond, &b->mutex);
    }
  }

  pthread_mutex_unlock(&b->mutex);
}

void barrier_destroy(barrier_t *b) {
  pthread_cond_destroy(&b->cond);
  pthread_mutex_destroy(&b->mutex);
}

void *worker_thread(void *arg) {
  worker_arg_t *w = (worker_arg_t *)arg;

  for (int step = 1; step <= NUM_STEPS; step++) {
    // Simulate varying work duration per thread
    for (volatile int i = 0; i < (w->tid + 1) * 200000; i++) {
    }

    printf("Thread %d finished phase %d work\n", w->tid, step);

    // Synchronize all threads before starting the next step
    barrier_wait(w->barrier);

    if (w->tid == 0) {
      printf("--- All threads synced after step %d ---\n", step);
    }

    // Second barrier ensures thread 0 prints the separator before anyone starts step + 1
    barrier_wait(w->barrier);
  }

  return NULL;
}

int main(void) {
  pthread_t threads[NUM_THREADS];
  worker_arg_t args[NUM_THREADS];
  barrier_t barrier;

  if (barrier_init(&barrier, NUM_THREADS) != 0) {
    fprintf(stderr, "Failed to initialize barrier\n");
    return EXIT_FAILURE;
  }

  for (int i = 0; i < NUM_THREADS; i++) {
    args[i].tid = i;
    args[i].barrier = &barrier;
    if (pthread_create(&threads[i], NULL, worker_thread, &args[i]) != 0) {
      fprintf(stderr, "Failed to create thread %d\n", i);
      return EXIT_FAILURE;
    }
  }

  for (int i = 0; i < NUM_THREADS; i++) {
    pthread_join(threads[i], NULL);
  }

  barrier_destroy(&barrier);
  return EXIT_SUCCESS;
}
