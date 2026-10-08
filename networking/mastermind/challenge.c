#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <ctype.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "protocol.h"
#include "discovery.h"
#include "terminal.h"
#include "challenge.h"
#include "logger.h"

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

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    // Log outgoing challenge request
    logger_log_packet("TCP", "0.0.0.0", local_port, peer->ip, peer->port, "MSG_CHALLENGE");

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
    char response[64];
    ssize_t n = recv(sock, response, sizeof(response) - 1, 0);
    if (n <= 0) {
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                printf("Challenge timed out: %s did not respond.\n", peer->name);
                fflush(stdout);
                sleep(2); // Keep visible before returing to discovery mode
            }
            else {
                perror("recv challenge response");
            }
        }
        else {
            printf("Challenge rejected or peer disconnected.\n");
            fflush(stdout);
            sleep(2);
        }

        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    response[n] = '\0';

    // Strip trailing '\n' and '\r'
    char clean_response[64];
    snprintf(clean_response, sizeof(clean_response), "%s", response);
    clean_response[strcspn(clean_response, "\r\n")] = '\0';

    // Log incoming challenge response
    char log_buffer[128];
    snprintf(log_buffer, sizeof(log_buffer), "CHALLENGE_RESPONSE payload=\"%s\"", clean_response);
    logger_log_packet("TCP", peer->ip, peer->port, "0.0.0.0", local_port, log_buffer);

    if(strncmp(response, MSG_ACCEPT, strlen(MSG_ACCEPT)) == 0) {
        printf("%s ACCEPTED your challenge! You are the Mastermind.\n", peer->name);

        // Reset receive timeout to infinite so gameplay guesses aren't prematurely timed out
        struct timeval zero_tv = {0, 0};
        if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &zero_tv, sizeof(zero_tv)) < 0) {
            perror("setsockopt reset SO_RCVTIMEO");
        }

        return sock; // Leave terminal in normal canonical mode for game inputs
    }
    else {
        printf("%s REJECTED your challenge.\n", peer->name);
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }
}

int handle_incoming_challenge(int peer_fd, const char *peer_ip, char *peer_name_out, size_t name_out_size) {
    // Keep terminal in raw mode while capturing user input interactively

    // Resolve peer port and local listening/connected port
    struct sockaddr_in peer_addr, local_addr;
    socklen_t peer_len = sizeof(peer_addr), local_len = sizeof(local_addr);
    uint16_t peer_port = 0, local_port = 0;

    if (getpeername(peer_fd, (struct sockaddr *)&peer_addr, &peer_len) == 0) {
        peer_port = ntohs(peer_addr.sin_port);
    }

    if (getsockname(peer_fd, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    // Read the incoming challenge packet
    char buffer[64];
    ssize_t n = recv(peer_fd, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        if (n < 0) {
            perror("recv inbound challenge");
        }
        close(peer_fd);
        return -1;
    }

    buffer[n] = '\0';

    // Strip trailing whitespaces/newlines
    char clean_buffer[64];
    snprintf(clean_buffer, sizeof(clean_buffer), "%s", buffer);
    clean_buffer[strcspn(clean_buffer, "\r\n")] = '\0';

    // Log inbound challenge request
    char log_buffer[128];
    snprintf(log_buffer, sizeof(log_buffer), "INBOUND_CHALLENGE payload=\"%s\"", clean_buffer);
    logger_log_packet("TCP", peer_ip, peer_port, "0.0.0.0", local_port, log_buffer);

    if (strncmp(buffer, MSG_CHALLENGE, strlen(MSG_CHALLENGE)) != 0) {
        fprintf(stderr, "Received invalid handshake packet\n");
        close(peer_fd);
        return -1;
    }

    // Attempt to resolve the challenger's display name from discovery table
    char challenger_name[MAX_NAME_LEN] = "Opponent";
    int count = discovery_get_peer_count();
    for (int i = 0; i < count; i++) {
        const struct peer_info *p = discovery_get_peer(i);
        if (p && strcmp(p->ip, peer_ip) == 0) {
            snprintf(challenger_name, sizeof(challenger_name), "%s", p->name);
            break;
        }
    }

    if (peer_name_out && name_out_size > 0) {
        snprintf(peer_name_out, name_out_size, "%s", challenger_name);
    }

    printf("\n\nYou have received a game challenge from %s! Accept? (yes/no): ", challenger_name);
    fflush(stdout);

    // Monitor both stdin and peer_fd with a 10-second timeout matching the challenger
    struct pollfd pfds[2];
    pfds[0].fd = STDIN_FILENO;
    pfds[0].events = POLLIN;

    pfds[1].fd = peer_fd;
    pfds[1].events = POLLIN;

    char ans[32];
    int ans_len = 0;
    double start_time = get_monotonic_time();

    while (1) {
        double elapsed = get_monotonic_time() - start_time;
        int remaining_ms = (int)((10.0 - elapsed) * 1000.0);
        if (remaining_ms <= 0) {
            printf("\nChallenge timed out waiting for input.\n");
            break;
        }

        int result = poll(pfds, 2, remaining_ms);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll challenge prompt");
            break;
        }

        if (result == 0) {
            printf("\nChallenge timed out.\n");
            fflush(stdout);
            sleep(2); // Keep visible
            break;
        }

        // Check if the challenger disconnected or timed out (POLLHUP, POLLERR, or POLLIN returning 0)
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            char peek_buffer[8];
            ssize_t peek_bytes = recv(peer_fd, peek_buffer, sizeof(peek_buffer), MSG_PEEK | MSG_DONTWAIT);
            if (peek_bytes <= 0) {
                printf("\nChallenger disconnected or cancelled the request.\n");
                close(peer_fd);
                sleep(2);
                return -1;
            }
        }

        // Handle user keyboard response
        if (pfds[0].revents & POLLIN) {
            char ch;
            ssize_t b = read(STDIN_FILENO, &ch, 1);
            if (b <= 0) {
                break;
            }

            if (ch == '\n' || ch == '\r') {
                ans[ans_len] = '\0';
                putchar('\n');
                fflush(stdout);

                for (int i = 0; ans[i]; i++) {
                    ans[i] = (char)tolower((unsigned char)ans[i]);
                }

                if (strcmp(ans, "yes") == 0 || strcmp(ans, "y") == 0) {
                    // Log outgoing accept reply
                    logger_log_packet("TCP", "0.0.0.0", local_port, peer_ip, peer_port, "MSG_ACCEPT");

                    if (send(peer_fd, MSG_ACCEPT, strlen(MSG_ACCEPT), 0) < 0) {
                        perror("send accept");
                        close(peer_fd);
                        return -1;
                    }

                    printf("You accepted! You are the Codebreaker.\n");
                    // Restore standard canonical mode now that the game begins
                    terminal_reset_mode();
                    return peer_fd;
                }

                break;
            }
            else if (ch == 127 || ch == '\b') {
                if (ans_len > 0) {
                    ans_len--;
                    printf("\b \b");
                    fflush(stdout);
                }
            }
            else if (ans_len < (int) sizeof(ans) - 1 && ch >= 32 && ch <= 126) {
                ans[ans_len++] = ch;
                putchar(ch);
                fflush(stdout);
            }
        }
    }

    // Log outgoing reject reply
    logger_log_packet("TCP", "0.0.0.0", local_port, peer_ip, peer_port, "MSG_REJECT");

    if (send(peer_fd, MSG_REJECT, strlen(MSG_REJECT), 0) < 0) {
        perror("send reject");
    }

    // Stays in raw mode so discovery returns seamlessly without extra transitions
    close(peer_fd);
    sleep(1);
    return -1;
}