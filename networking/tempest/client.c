#include "client.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/socket.h>

static int get_remaining_ms(const struct timespec *timeout) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    long sec_diff = timeout->tv_sec - now.tv_sec;
    long nsec_diff = timeout->tv_nsec - now.tv_nsec;
    long remaining_ms = (sec_diff * 1000) + (nsec_diff / 1000000);

    return (remaining_ms > 0) ? (int)remaining_ms : 0;
}

int resolve_host(const char *host, const char *port, struct addrinfo **result) {
    struct addrinfo hints;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;    // Allow IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // TCP socket
    hints.ai_flags = 0;
    hints.ai_protocol = 0;          // Any protocol

    int status = getaddrinfo(host, port, &hints, result);
    if (status != 0){
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return -1;
    }

    return 0;
}

int connect_to_host(struct addrinfo *result, const struct timespec *timeout) {
    int sockfd = -1;
    struct addrinfo *p;

    // Loop through all the results and connect to the first valid entry
    for (p = result; p!= NULL; p = p->ai_next) {
        int timeout_ms = get_remaining_ms(timeout);
        if (timeout_ms <= 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            return -1;
        }

        if ((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1) {
            perror("tempest: socket");
            continue;
        }

        // Set socket to non-blocking.
        int flags = fcntl(sockfd, F_GETFL, 0);
        if (flags == -1 || fcntl(sockfd, F_SETFL, flags | O_NONBLOCK) == -1) {
            perror("tempest: fcntl");
            close(sockfd);
            continue;
        }

        if (connect(sockfd, p->ai_addr, p->ai_addrlen) == 0) {
            // Immediate connection
            return sockfd;
        }

        if (errno != EINPROGRESS) {
            perror("tempest: connect");
            close(sockfd);
            continue;
        }

        // Wait for handshake completion
        struct pollfd pfd = {
            .fd = sockfd,
            .events = POLLOUT,
            .revents = 0
        };

        int poll_result;
        do {
            timeout_ms = get_remaining_ms(timeout);
            if (timeout_ms <= 0) {
                poll_result = 0;
                break;
            }
            poll_result = poll(&pfd, 1, timeout_ms);
        } while(poll_result < 0 && errno == EINTR);

        if (poll_result == 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            close(sockfd);
            return -1; // Overall 10 seconds timeout occurred
        }

        if (poll_result < 0) {
            perror("tempest: poll");
            close(sockfd);
            continue;
        }

        // Check if the connection succeeded or failed via SO_ERROR
        int so_error = 0;
        socklen_t len = sizeof(so_error);
        if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
            perror("tempest: getsockopt");
            close(sockfd);
            continue;
        }

        if (so_error != 0) {
            errno = so_error;
            perror("tempest: connect");
            close(sockfd);
            continue;
        }

        // Connected successfully
        return sockfd;
    }

    fprintf(stderr, "tempest: failed to connect\n");
    return -1;
}

int sendall(int sockfd, const char *buffer, size_t len, const struct timespec *timeout) {
    size_t total_sent = 0;

    while (total_sent < len) {
        int timeout_ms = get_remaining_ms(timeout);
        if (timeout_ms <= 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            return -1;
        }

        struct pollfd pfd = {
            .fd = sockfd,
            .events = POLLOUT,
            .revents = 0
        };

        int poll_result = poll(&pfd, 1, timeout_ms);
        if (poll_result == 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            return -1;
        }

        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }

            perror("tempest: poll");
            return -1;
        }

        if(pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "tempest: socket error during send\n");
            return -1;
        }

        if (pfd.revents & POLLOUT) {
            ssize_t n = send(sockfd, buffer + total_sent, len - total_sent, 0);
            if (n < 0) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                perror("tempest: send");
                return -1;
            }

            total_sent += (size_t)n;
        }
    }

    return 0;
}

char *recv_response(int sockfd, const struct timespec *timeout) {
    size_t capacity = 4096;
    size_t total_received = 0;
    char *buffer = malloc(capacity);
    if (!buffer) {
        perror("tempest: malloc");
        return NULL;
    }

    while (1) {
        int timeout_ms = get_remaining_ms(timeout);
        if (timeout_ms <= 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            free(buffer);
            return NULL;
        }

        struct pollfd pfd = {
            .fd = sockfd,
            .events = POLLIN,
            .revents = 0
        };

        int poll_result = poll(&pfd, 1, timeout_ms);
        if (poll_result == 0) {
            fprintf(stderr, "tempest: connection timed out\n");
            free(buffer);
            return NULL;
        }

        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("tempest: poll");
            free(buffer);
            return NULL;
        }

        if (pfd.revents & (POLLERR | POLLNVAL)) {
            fprintf(stderr, "tempest: socket error during receive\n");
            free(buffer);
            return NULL;
        }

        if (pfd.revents & (POLLIN | POLLHUP)) {
            // Ensure capacity for at least 1024 bytes plus null-terminator
            if (total_received + 1024 + 1 > capacity) {
                size_t new_capacity = capacity * 2;
                char *new_buffer = realloc(buffer, new_capacity);
                if (!new_buffer) {
                    perror("tempest: realloc");
                    free(buffer);
                    return NULL;
                }

                buffer = new_buffer;
                capacity = new_capacity;
            }

            ssize_t n = recv(sockfd, buffer + total_received, capacity - total_received - 1, 0);
            if (n < 0) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                perror("tempest: recv");
                free(buffer);
                return NULL;
            }

            if (n == 0) {
                // Server closed connection (EOF)
                break;
            }

            total_received += (size_t)n;
        }
    }

    buffer[total_received] = '\0';
    return buffer;
}

