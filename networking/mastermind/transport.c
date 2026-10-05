#include <stddef.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include "transport.h"

bool transport_send_all(int sock, const void *buffer, size_t len) {
    const char *ptr = (const char *)buffer;
    while (len > 0) {
        ssize_t written = send(sock, ptr, len, 0);

        if (written <= 0) {
            if (written < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }

            return false;
        }

        ptr += written;
        len -= written;
    }

    return true;
}

ssize_t transport_recv_line(int sock, char *buffer, size_t max_len) {
    size_t total = 0;
    while (total < max_len - 1) {
        char ch;
        ssize_t n = recv(sock, &ch, 1, 0);

        if (n == 0) {
            return 0; // Remote closed connection
        }

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }

            return -1; // Socket error
        }

        if (ch == '\n') {
            break;
        }

        if (ch != '\r') {
            buffer[total++] = ch;
        }
    }

    buffer[total] = '\0';
    return (ssize_t)total;
}