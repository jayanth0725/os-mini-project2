#include "client.h"
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>

int resolve_host(const char *host, const char *port, struct addrinfo **result) {
    struct addrinfo hints;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;    // Allow IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // Datagram socket
    hints.ai_flags = 0;
    hints.ai_protocol = 0;          // Any protocol

    int status = getaddrinfo(host, port, &hints, result);
    if (status != 0){
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return -1;
    }

    return 0;
}