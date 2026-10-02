#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include "protocol.h"
#include "discovery.h"

#define MAX_PORT_BIND_ATTEMPTS 100

static double get_monotonic_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

// Binds TCP listen socket, incrementing port if EADDRINUSE is encountered
static int setup_tcp_listener(uint16_t *port_out) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("tcp socket");
        return -1;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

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

int main(int argc, char *argv[]) {
    char player_name[MAX_NAME_LEN];
    printf("Enter your player name: ");

    if (!fgets(player_name, sizeof(player_name), stdin)) {
        return EXIT_FAILURE;
    }

    player_name[strcspn(player_name, "\r\n")] = '\0';
    if (strlen(player_name) == 0) {
        strcpy(player_name, "Player");
    }

    uint16_t my_listen_port = (uint16_t)(8000 + (getpid() % 1000));
    int tcp_listen_sock = setup_tcp_listener(&my_listen_port);
    if (tcp_listen_sock < 0) {
        return EXIT_FAILURE;
    }

    int discovery_sock = discovery_init(DEFAULT_BROADCAST_PORT);
    if (discovery_sock < 0) {
        fprintf(stderr, "Failed to initialise discovery socket\n");
        close(tcp_listen_sock);
        return EXIT_FAILURE;
    }

    enum { POLL_DISCOVERY = 0, POLL_TCP, POLL_STDIN, POLL_COUNT };
    struct pollfd pfds[POLL_COUNT];

    pfds[POLL_DISCOVERY].fd = discovery_sock;
    pfds[POLL_DISCOVERY].events = POLLIN;

    pfds[POLL_TCP].fd = tcp_listen_sock;
    pfds[POLL_TCP].events = POLLIN;

    pfds[POLL_STDIN].fd = STDIN_FILENO;
    pfds[POLL_STDIN].events = POLLIN;

    double last_broadcast = -BROADCAST_INTERVAL_SEC;
    printf("[Discovery] Broadcasting on port %d as %s (listen port: %u)...\n", DEFAULT_BROADCAST_PORT, player_name, my_listen_port);

    while (1) {
        double now = get_monotonic_time();

        // Broadcast presence every 2 seconds
        if ((now - last_broadcast) >= BROADCAST_INTERVAL_SEC) {
            discovery_broadcast_send(discovery_sock, DEFAULT_BROADCAST_PORT, player_name, my_listen_port);
            last_broadcast = now;
        }

        // Poll with 100ms slice so timing checks remain reactive
        int ret = poll(pfds, POLL_COUNT, 100);
        if (ret < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }

        // Drain all incoming UDP discovery announcements
        if (pfds[POLL_DISCOVERY].revents & POLLIN) {
            discovery_handle_packet(discovery_sock, player_name, my_listen_port);
        }

        // Placeholder for TCP match connection requests
        if (pfds[POLL_TCP].revents & POLLIN) {
            struct sockaddr_in client_addr;
            socklen_t clen = sizeof(client_addr);
            int peer_fd = accept(tcp_listen_sock, (struct sockaddr *)&client_addr, &clen);
            if (peer_fd >= 0) {
                printf("[TCP] Inbound connection established (fd=%d)\n", peer_fd);
                close(peer_fd); // Handle or store connection fd as gameplay progresses
            }
        }

        // Interactive keyboard input
        if (pfds[POLL_STDIN].revents & POLLIN) {
            char cmd_buf[128];
            if (fgets(cmd_buf, sizeof(cmd_buf), stdin)) {
                cmd_buf[strcspn(cmd_buf, "\r\n")] = '\0';
                if (strcmp(cmd_buf, "peers") == 0) {
                    const struct peer_info *peers = discovery_get_peers();
                    int count = discovery_get_peer_count();
                    printf("--- Online Peers (%d) ---\n", count);
                    for (int i = 0; i < count; i++) {
                        printf("[%d] %s @ %s:%u\n", i + 1, peers[i].name, peers[i].ip, peers[i].port);
                    }
                } else if (strcmp(cmd_buf, "quit") == 0) {
                    break;
                }
            }
        }
    }

    close(discovery_sock);
    close(tcp_listen_sock);
    return EXIT_SUCCESS;
}