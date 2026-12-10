/*
 * Before writing to a file through mmap(), you must ensure that the file is large enough
 * to accommodate the data you're going to write.
 * However, you don't necessarily need to write a dummy byte. A better approach is to use
 * ftruncate(). Why use ftruncate() instead of a dummy byte? Both approaches achieve the same goal,
 * but ftruncate() is cleaner.
 *
 * Since the program writes integers in binary format, Use
 * od -An -td4 data.txt
 * to see the output.
 */
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int main() {
  int fd;
  int *ptr;
  int n = 5;

  // Create the file
  fd = open("data.txt", O_RDWR | O_CREAT | O_TRUNC, 0666);

  // Set the file size to accommodate 5 integers
  ftruncate(fd, n * sizeof(int));

  // Map the file into memory
  ptr = mmap(NULL, n * sizeof(int), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

  // Write integers directly into mapped memory
  for (int i = 0; i < n; i++) {
    ptr[i] = (i + 1) * 10;
  }

  // Unmap and close
  munmap(ptr, n * sizeof(int));
  close(fd);

  return 0;
}
