#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <termios.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include "protocol.h"
#include "discovery.h"

#define MAX_PORT_BIND_ATTEMPTS 100

static struct termios orig_termios;
static int term_is_raw = 0;

static void reset_terminal_mode(void) {
    if (term_is_raw) {
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
        tcflush(STDIN_FILENO, TCIFLUSH);
        term_is_raw = 0;
    }
}

static void set_raw_noncanonical_mode(void) {
    if (tcgetattr(STDIN_FILENO, &orig_termios) < 0) {
        perror("tcgetattr");
        return;
    }
    atexit(reset_terminal_mode);

    struct termios raw = orig_termios;
    // Disable canonical mode and echo so characters are handled immediately
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) {
        perror("tcsetattr");
        return;
    }

    term_is_raw = 1;
}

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

// Initiates challenge to peer. Returns persistent game socket or -1.
static int initiate_challenge(const struct peer_info *peer) {
    reset_terminal_mode(); // Restore standard terminal for direct interaction
    printf("\nConnecting to %s at %s:%u...\n", peer->name, peer->ip, peer->port);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        set_raw_noncanonical_mode();
        return -1;
    }

    struct sockaddr_in saddr;
    memset(&saddr, 0, sizeof(saddr));
    saddr.sin_family = AF_INET;
    saddr.sin_port = htons(peer->port);
    if (inet_pton(AF_INET, peer->ip, &saddr.sin_addr) <= 0) {
        perror("inet_pton");
        close(sock);
        set_raw_noncanonical_mode();
        return -1;
    }

    if (connect(sock, (struct sockaddr *)&saddr, sizeof(saddr)) < 0) {
        perror("connect failed");
        close(sock);
        set_raw_noncanonical_mode();
        return -1;
    }

    // Send challenge verb
    if (send(sock, MSG_CHALLENGE, strlen(MSG_CHALLENGE), 0) < 0) {
        perror("send challenge");
        close(sock);
        set_raw_noncanonical_mode();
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
        set_raw_noncanonical_mode();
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
        set_raw_noncanonical_mode();
        return -1;
    }
}

// Handles incoming challenge. Returns persistent game socket or -1.
static int handle_incoming_challenge(int peer_fd) {
    reset_terminal_mode();
    char buffer[64];
    ssize_t n = recv(peer_fd, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        if (n < 0) {
            perror("recv inbound challenge");
            close(peer_fd);
            set_raw_noncanonical_mode();
            return -1;
        }
    }

    if (strncmp(buffer, MSG_CHALLENGE, strlen(MSG_CHALLENGE)) != 0) {
        fprintf(stderr, "Received invalid handshake packet\n");
        close(peer_fd);
        set_raw_noncanonical_mode();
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
                set_raw_noncanonical_mode();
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
    set_raw_noncanonical_mode();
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
        close(tcp_listen_sock);
        return EXIT_FAILURE;
    }

    set_raw_noncanonical_mode();

    char input_buffer[128] = {0};
    int input_len = 0;

    discovery_render_table(input_buffer);

    enum { POLL_DISCOVERY = 0, POLL_TCP, POLL_STDIN, POLL_COUNT };
    struct pollfd pfds[POLL_COUNT];

    pfds[POLL_DISCOVERY].fd = discovery_sock;
    pfds[POLL_DISCOVERY].events = POLLIN;

    pfds[POLL_TCP].fd = tcp_listen_sock;
    pfds[POLL_TCP].events = POLLIN;

    pfds[POLL_STDIN].fd = STDIN_FILENO;
    pfds[POLL_STDIN].events = POLLIN;

    double last_broadcast = -BROADCAST_INTERVAL_SEC;
    double last_evict_check = 0;
    int game_sock = -1;
    int is_mastermind = 0;

    while (1) {
        double now = get_monotonic_time();

        // Broadcast presence every 2 seconds
        if ((now - last_broadcast) >= BROADCAST_INTERVAL_SEC) {
            discovery_broadcast_send(discovery_sock, DEFAULT_BROADCAST_PORT, player_name, my_listen_port);
            last_broadcast = now;
        }

        // Peer eviction check every 1 second
        if ((now - last_evict_check) >= 1.0) {
            int evicted = discovery_evict_expired_peers();
            // Re-render if an entry expired or simply to update the 'Last Seen' labels
            if (evicted || discovery_get_peer_count() > 0) {
                discovery_render_table(input_buffer);
            }

            last_evict_check = now;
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
            if (discovery_handle_packet(discovery_sock, player_name, my_listen_port)) {
                discovery_render_table(input_buffer);
            }
        }

        // TCP match connection requests
        if (pfds[POLL_TCP].revents & POLLIN) {
            struct sockaddr_in client_addr;
            socklen_t clen = sizeof(client_addr);
            int peer_fd = accept(tcp_listen_sock, (struct sockaddr *)&client_addr, &clen);
            if (peer_fd >= 0) {
                // Clear active input line buffer before the prompt takes over
                input_len = 0;
                input_buffer[0] = '\0';

                int accepted_sock = handle_incoming_challenge(peer_fd);
                if (accepted_sock >= 0) {
                    game_sock = accepted_sock;
                    is_mastermind = 0;
                    break;
                }
                else {
                    discovery_render_table(input_buffer);
                }
            }
            else {
                perror("accept");
            }
        }

        // Interactive keyboard input
        if (pfds[POLL_STDIN].revents & POLLIN) {
            char ch;
            ssize_t bytes_read = read(STDIN_FILENO, &ch, 1);
            if (bytes_read < 0) {
                perror("read stdin");
                break;
            }
            else if (bytes_read == 0) {
                break;
            }

            if (ch == '\n' || ch == '\r') {
                input_buffer[input_len] = '\0';

                int target_id = -1;
                if (sscanf(input_buffer, "challenge %d", &target_id) == 1) {
                    const struct peer_info *target = discovery_get_peer(target_id - 1);
                    if (target) {
                        int established = initiate_challenge(target);
                        if (established >= 0) {
                            game_sock = established;
                            is_mastermind = 1;
                            break;
                        }
                    }
                    else {
                        printf("\nInvalid ID: %d\n", target_id);
                        sleep(1);
                    }
                }
                else if (strcmp(input_buffer, "quit") == 0) {
                    reset_terminal_mode();
                    close(discovery_sock);
                    close(tcp_listen_sock);
                    return EXIT_SUCCESS;
                }

                input_len = 0;
                input_buffer[0] = '\0';
                discovery_render_table(input_buffer);
            }
            else if (ch == 127 || ch == '\b') {
                if (input_len > 0) {
                    input_len--;
                    input_buffer[input_len] = '\0';
                    discovery_render_table(input_buffer);
                }
            }
            else if (ch >= 32  && ch <= 126) {
                if (input_len < (int)sizeof(input_buffer) - 1) {
                    input_buffer[input_len++] = ch;
                    input_buffer[input_len] = '\0';
                    putchar(ch);
                    fflush(stdout);
                }
            }
        }
    }

    printf("\nTransitioning to Gameplay Loop (Role: %s, Socket FD: %d)...\n", is_mastermind ? "Mastermind" : "Codebreaker", game_sock);

    if(game_sock >= 0) {
        close(game_sock);
    }
    close(discovery_sock);
    close(tcp_listen_sock);
    return EXIT_SUCCESS;
}