#ifndef CLIENT_H
#define CLIENT_H

#include <netdb.h>

// Function to resolve hostname and port using getaddrinfo
int resolve_host(const char *host, const char *port, struct addrinfo **result);

// Attempts to connect to the host and returns the file descriptor of the socket upon success
int connect_to_host(struct addrinfo *result);

#endif