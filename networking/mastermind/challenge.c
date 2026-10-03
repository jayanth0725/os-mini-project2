#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "protocol.h"
#include "discovery.h"
#include "terminal.h"
#include "challenge.h"

int setup_tcp_listener(uint16_t *port_out) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("tcp socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEADDR");
        close(sock);
        return -1;
    }

    uint16_t port = *port_out;
    for (int attempt = 0; attempt < MAX_PORT_BIND_ATTEMPTS; attempt++, port++) {
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);

        if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            if (listen(sock, 5) < 0) {
                perror("tcp listen");
                close(sock);
                return -1;
            }
            *port_out = port;
            return sock;
        }

        if (errno != EADDRINUSE) {
            perror("tcp bind");
            close(sock);
            return -1;
        }
    }

    fprintf(stderr, "Failed to bind TCP listen socket after %d attempts\n", MAX_PORT_BIND_ATTEMPTS);
    close(sock);
    return -1;
}

int initiate_challenge(const struct peer_info *peer) {
    terminal_reset_mode(); // Restore standard terminal for direct interaction
    printf("\nConnecting to %s at %s:%u...\n", peer->name, peer->ip, peer->port);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        terminal_set_raw_mode();
        return -1;
    }

    struct sockaddr_in saddr;
    memset(&saddr, 0, sizeof(saddr));
    saddr.sin_family = AF_INET;
    saddr.sin_port = htons(peer->port);
    if (inet_pton(AF_INET, peer->ip, &saddr.sin_addr) <= 0) {
        perror("inet_pton");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    if (connect(sock, (struct sockaddr *)&saddr, sizeof(saddr)) < 0) {
        perror("connect failed");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    // Send challenge verb
    if (send(sock, MSG_CHALLENGE, strlen(MSG_CHALLENGE), 0) < 0) {
        perror("send challenge");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    // Set a 10-second receive timeout for the challenge reply
    struct timeval tv;
    tv.tv_sec = 10;
    tv.tv_usec = 0;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        perror("setsockopt SO_RCVTIMEO");
    }

    printf("Challenge sent! Waiting for %s to respond...\n", peer->name);
    char resp[64];
    ssize_t n = recv(sock, resp, sizeof(resp) - 1, 0);
    if (n <= 0) {
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                printf("Challenge timed out: %s did not respond.\n", peer->name);
            }
            else {
                perror("recv challenge response");
            }
        }
        else {
            printf("Challenge rejected or peer disconnected.\n");
        }

        close(sock);
        sleep(2);
        terminal_set_raw_mode();
        return -1;
    }

    resp[n] = '\0';
    if(strncmp(resp, MSG_ACCEPT, strlen(MSG_ACCEPT)) == 0) {
        printf("%s ACCEPTED your challenge! You are the Mastermind.\n", peer->name);
        return sock; // Leave terminal in normal canonical mode for game inputs
    }
    else {
        printf("%s REJECTED your challenge.\n", peer->name);
        close(sock);
        sleep(2);
        terminal_set_raw_mode();
        return -1;
    }
}

int handle_incoming_challenge(int peer_fd) {
    terminal_reset_mode();
    char buffer[64];
    ssize_t n = recv(peer_fd, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        if (n < 0) {
            perror("recv inbound challenge");
            close(peer_fd);
            terminal_set_raw_mode();
            return -1;
        }
    }

    if (strncmp(buffer, MSG_CHALLENGE, strlen(MSG_CHALLENGE)) != 0) {
        fprintf(stderr, "Received invalid handshake packet\n");
        close(peer_fd);
        terminal_set_raw_mode();
        return -1;
    }

    printf("\n\nYou have received a game challenge! Accept? (yes/no): ");
    fflush(stdout);

    char ans[32];
    if (fgets(ans, sizeof(ans), stdin)) {
        ans[strcspn(ans, "\r\n")] = '\0';
        if (strcmp(ans, "yes") == 0 || strcmp(ans, "y") == 0) {
            if (send(peer_fd, MSG_ACCEPT, strlen(MSG_ACCEPT), 0) < 0) {
                perror("send accept");
                close(peer_fd);
                terminal_set_raw_mode();
                return -1;
            }

            printf("You accepted! You are the Codebreaker.\n");
            return peer_fd; // Leave normal terminal mode for guessing rounds
        }
    }

    if (send(peer_fd, MSG_REJECT, strlen(MSG_REJECT), 0) < 0) {
        perror("send reject");
    }

    close(peer_fd);
    terminal_set_raw_mode();
    return -1;
}