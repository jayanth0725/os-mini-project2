#ifndef CLIENT_H
#define CLIENT_H

#include <netdb.h>
#include <stddef.h>
#include <time.h>

// Function to resolve hostname and port using getaddrinfo
int resolve_host(const char *host, const char *port, struct addrinfo **result);

// Attempts to connect to the host within the 10-second timeout. Returns the file descriptor of the socket on success, -1 on failure.
int connect_to_host(struct addrinfo *result, const struct timespec *timeout);

// Sends all bytes over sockfd, with a 10-second timeout. Returns 0 on success, -1 on timeout or socket error.
int sendall(int sockfd, const char *buffer, size_t len, const struct timespec *timeout);

// Reads until EOF or error into a dynamically allocated buffer. Returns heap buffer or NULL on error.
char *recv_response(int sockfd, const struct timespec *timeout);

#endif