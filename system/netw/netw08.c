/*
 * epollserver.c -- A simple multiperson chat server
 *
 * Uses Linux epoll() to handle multiple client connections.
 * Messages received from one client are broadcast to all others.
 */

#include <arpa/inet.h>   // IP address conversion
#include <errno.h>       // Error handling
#include <fcntl.h>       // fcntl(), O_NONBLOCK
#include <netdb.h>       // getaddrinfo()
#include <netinet/in.h>  // IPv4 and IPv6 structures
#include <stdio.h>       // printf(), perror()
#include <stdlib.h>      // malloc(), realloc(), exit()
#include <string.h>      // memset()
#include <sys/epoll.h>   // epoll functions
#include <sys/socket.h>  // Socket functions
#include <sys/types.h>
#include <unistd.h>  // close()

#define PORT "9034"
#define MAXFDS 16 * 1024

// Extract IPv4 or IPv6 address from sockaddr.
void *get_in_addr(struct sockaddr *sa) {
  if (sa->sa_family == AF_INET) {
    // IPv4 address
    return &(((struct sockaddr_in *)sa)->sin_addr);
  }

  // IPv6 address
  return &(((struct sockaddr_in6 *)sa)->sin6_addr);
}

// Add a client socket descriptor to our array.
void add_to_fds(int *fds[], int newfd, int *fd_count, int *fd_size) {
  // If the array is full, double its capacity.
  if (*fd_count == *fd_size) {
    *fd_size *= 2;

    *fds = realloc(*fds, sizeof(**fds) * (*fd_size));
  }

  // Store the new client descriptor.
  (*fds)[*fd_count] = newfd;

  (*fd_count)++;
}

// Remove a client socket descriptor from our array.
void del_from_fds(int *fds[], int fd, int *fd_count) {
  for (int i = 0; i < *fd_count; i++) {
    if ((*fds)[i] == fd) {
      // Replace removed element with the last element.
      (*fds)[i] = (*fds)[*fd_count - 1];

      (*fd_count)--;

      return;
    }
  }
}

int main(void) {
  // Disable stdout buffering.
  setvbuf(stdout, NULL, _IONBF, 0);

  // Allocate memory for client socket descriptors.
  int *fds = malloc(sizeof(int) * MAXFDS);

  int fd_count = 0;
  int fd_size = MAXFDS;

  int listener;
  int newfd;

  // Stores connecting client's address.
  struct sockaddr_storage remoteaddr;
  socklen_t addrlen;

  char buf[256];
  int nbytes;

  char remoteIP[INET6_ADDRSTRLEN];

  int yes = 1;

  int i, j, rv;

  struct addrinfo hints, *ai, *p;

  // ----------------------------------------
  // STEP 1: Prepare address information
  // ----------------------------------------

  memset(&hints, 0, sizeof hints);

  // Support IPv4 and IPv6.
  hints.ai_family = AF_UNSPEC;

  // TCP socket.
  hints.ai_socktype = SOCK_STREAM;

  // Bind to a local interface.
  hints.ai_flags = AI_PASSIVE;

  // Resolve local address and port.
  if ((rv = getaddrinfo(NULL, PORT, &hints, &ai)) != 0) {
    fprintf(stderr, "selectserver: %s\n", gai_strerror(rv));

    exit(1);
  }

  // ----------------------------------------
  // STEP 2: Create and bind listening socket
  // ----------------------------------------

  for (p = ai; p != NULL; p = p->ai_next) {
    listener = socket(p->ai_family, p->ai_socktype, p->ai_protocol);

    if (listener < 0) {
      continue;
    }

    // Allow reuse of the local address.
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int));

    // Bind socket to address and port.
    if (bind(listener, p->ai_addr, p->ai_addrlen) < 0) {
      close(listener);

      continue;
    }

    break;
  }

  // Check whether binding succeeded.
  if (p == NULL) {
    fprintf(stderr, "epoll: failed to bind\n");

    exit(2);
  }

  freeaddrinfo(ai);

  // ----------------------------------------
  // STEP 3: Start listening
  // ----------------------------------------

  if (listen(listener, 10) == -1) {
    perror("listen");

    exit(3);
  }

  // ----------------------------------------
  // STEP 4: Make listener nonblocking
  // ----------------------------------------

  int flags = fcntl(listener, F_GETFL, 0);

  if (flags == -1) {
    perror("getfl failed");

    exit(EXIT_FAILURE);
  }

  // Add O_NONBLOCK flag.
  fcntl(listener, F_SETFL, flags | O_NONBLOCK);

  // ----------------------------------------
  // STEP 5: Create epoll instance
  // ----------------------------------------

  int epollfd = epoll_create1(0);

  if (epollfd < 0) {
    perror("epoll_create1");

    exit(EXIT_FAILURE);
  }

  // ----------------------------------------
  // STEP 6: Register listener with epoll
  // ----------------------------------------

  // what kind of event we want epoll to monitor and which socket the event belongs to.
  // struct epoll_event {
  //     uint32_t events;
  //     epoll_data_t data;
  // };
  //
  //  Conceptually:
  //    events: What activity should epoll monitor?
  //    data: What information should epoll return when that activity occurs?
  //
  struct epoll_event accept_event;
  // "When you report an event, associate it with this socket descriptor."
  accept_event.data.fd = listener;

  // Notify when a new connection is available.
  accept_event.events = EPOLLIN;

  if (epoll_ctl(epollfd, EPOLL_CTL_ADD, listener, &accept_event) < 0) {
    perror("epoll_ctl EPOLL_CTL_ADD");

    exit(EXIT_FAILURE);
  }

  // Allocate memory for events returned by epoll_wait().
  struct epoll_event *events = calloc(MAXFDS, sizeof(struct epoll_event));

  if (events == NULL) {
    perror("unable to allocate memory for epoll_events");

    exit(EXIT_FAILURE);
  }

  // ========================================
  // STEP 7: Main event loop
  // ========================================

  for (;;) {
    // Wait until one or more sockets are ready.
    //
    // epoll_wait() blocks until an event occurs.
    //
    // -1 means wait indefinitely.
    int nready = epoll_wait(epollfd, events, MAXFDS, -1);

    // Process all ready events.
    for (i = 0; i < nready; i++) {
      // Check for socket errors.
      if (events[i].events & EPOLLERR) {
        perror("epoll_wait returned EPOLLERR");

        exit(EXIT_FAILURE);
      }

      // ====================================
      // CASE 1: New client connection
      // ====================================

      if (events[i].data.fd == listener) {
        addrlen = sizeof remoteaddr;

        // Accept the new client.
        newfd = accept(listener, (struct sockaddr *)&remoteaddr, &addrlen);

        if (newfd < 0) {
          if (errno == EAGAIN || errno == EWOULDBLOCK) {
            printf("accept returned EAGAIN or EWOULDBLOCK\n");

          } else {
            perror("accept");

            exit(1);
          }

        } else {
          // Print connecting client's IP address.
          printf(
              "epoll: new connection from %s "
              "on socket %d\n",

              inet_ntop(remoteaddr.ss_family, get_in_addr((struct sockaddr *)&remoteaddr), remoteIP,
                        INET6_ADDRSTRLEN),

              newfd);

          // Make client socket nonblocking.
          int flags = fcntl(newfd, F_GETFL, 0);

          if (flags == -1) {
            perror("getfl failed");

            exit(EXIT_FAILURE);
          }

          fcntl(newfd, F_SETFL, flags | O_NONBLOCK);

          // Register new client socket with epoll.
          struct epoll_event event = {0};

          event.data.fd = newfd;

          // EPOLLIN: Monitor incoming data.
          // EPOLLET: Use edge-triggered notification.
          event.events |= EPOLLIN | EPOLLET;

          if (epoll_ctl(epollfd, EPOLL_CTL_ADD, newfd, &event) < 0) {
            perror("epoll_ctl EPOLL_CTL_ADD");

            exit(EXIT_FAILURE);
          }

          // Store client descriptor in our array.
          add_to_fds(&fds, newfd, &fd_count, &fd_size);
        }

      } else {
        // ====================================
        // CASE 2: Existing client has data
        // ====================================

        int fd = events[i].data.fd;

        if (events[i].events & EPOLLIN) {
          // Receive data from client.
          nbytes = recv(fd, buf, sizeof buf, 0);

          // ====================================
          // CASE 2A: Client disconnected/error
          // ====================================

          if (nbytes <= 0) {
            if (nbytes < 0) {
              perror("recv");

            } else {
              printf("epoll: socket %d hung up\n", fd);

              // Remove socket from epoll.
              if (epoll_ctl(epollfd, EPOLL_CTL_DEL, fd, NULL) < 0) {
                perror("epoll_ctl EPOLL_CTL_DEL");

                exit(EXIT_FAILURE);
              }
            }

            // Close disconnected socket.
            close(fd);

            // Remove descriptor from client array.
            del_from_fds(&fds, fd, &fd_count);

          } else {
            // ====================================
            // CASE 2B: Broadcast received message
            // ====================================

            // Send received data to every client
            // except the original sender.
            for (j = 0; j < fd_count; j++) {
              int dest_fd = fds[j];

              if (dest_fd != fd && dest_fd != listener) {
                // Forward message to destination.
                if (send(dest_fd, buf, nbytes, 0) == -1) {
                  perror("send failed");

                  exit(EXIT_FAILURE);
                }
              }
            }
          }
        }
      }
    }
  }

  return 0;
}
