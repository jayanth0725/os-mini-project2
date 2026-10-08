#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <ctype.h>
#include <termios.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "protocol.h"
#include "discovery.h"
#include "terminal.h"
#include "challenge_udp.h"
#include "logger.h"

int setup_udp_listener(uint16_t *port_out) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("udp socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEADDR");
        close(sock);
        return -1;
    }

#ifdef SO_REUSEPORT
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEPORT");
        close(sock);
        return -1;
    }
#endif

    // Try successive ports if the chosen port is already occupied
    uint16_t port = *port_out;
    for (int attempt = 0; attempt < MAX_PORT_BIND_ATTEMPTS; attempt++, port++) {
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);

        if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            *port_out = port;
            return sock;
        }

        if (errno != EADDRINUSE) {
            perror("udp bind");
            close(sock);
            return -1;
        }
    }

    fprintf(stderr, "Failed to bind UDP listen socket after %d attempts\n", MAX_PORT_BIND_ATTEMPTS);
    close(sock);
    return -1;
}

int initiate_challenge_udp(const struct peer_info *peer) {
    terminal_reset_mode();
    printf("\n[Cost-Cutting UDP] Connecting to %s at %s:%u...\n", peer->name, peer->ip, peer->port);

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("udp socket");
        terminal_set_raw_mode();
        return -1;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#ifdef SO_REUSEPORT
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
#endif

    // Explicitly bind client socket to an ephemeral port
    struct sockaddr_in my_client_addr;
    memset(&my_client_addr, 0, sizeof(my_client_addr));
    my_client_addr.sin_family = AF_INET;
    my_client_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    my_client_addr.sin_port = htons(0);

    if (bind(sock, (struct sockaddr *)&my_client_addr, sizeof(my_client_addr)) < 0) {
        perror("bind client udp");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    struct sockaddr_in peer_addr;
    memset(&peer_addr, 0, sizeof(peer_addr));
    peer_addr.sin_family = AF_INET;
    peer_addr.sin_port = htons(peer->port);
    if (inet_pton(AF_INET, peer->ip, &peer_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    // Extract ephemeral port assigned during bind() for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    // Log outgoing UDP challenge datagram
    logger_log_packet("UDP", "0.0.0.0", local_port, peer->ip, peer->port, "MSG_CHALLENGE");

    // Send challenge request to peer's listening UDP port
    if (sendto(sock, MSG_CHALLENGE, strlen(MSG_CHALLENGE), 0, (struct sockaddr *)&peer_addr, sizeof(peer_addr)) < 0) {
        perror("sendto challenge");
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    printf("Challenge sent! Waiting for %s to respond...\n", peer->name);
    fflush(stdout);

    // Wait for up to 10 seconds for the opponent's reply
    struct pollfd pfd = {
        .fd = sock,
        .events = POLLIN,
        .revents = 0
    };

    double start_time = get_monotonic_time();
    int result = 0;

    while (1) {
        double elapsed_time = get_monotonic_time() - start_time;
        int remaining_ms = (int)((10.0 - elapsed_time) * 1000.0);
        if (remaining_ms <= 0) {
            result = 0;
            break;
        }

        result = poll(&pfd, 1, remaining_ms);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }

            perror("poll challenge reply");
            break;
        }

        break;
    }

    if (result <= 0) {
        printf("\r\nChallenge timed out: %s did not respond.\r\n", peer->name);
        fflush(stdout);
        sleep(2); // Keep the message visible before discovery wipes the screen
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    // Read acceptance/rejection message and capture their active sending address
    struct sockaddr_in reply_addr;
    socklen_t reply_len = sizeof(reply_addr);
    char response[64];
    ssize_t n = recvfrom(sock, response, sizeof(response) -1, 0, (struct sockaddr *)&reply_addr, &reply_len);
    if (n <= 0) {
        printf("\r\nChallenge rejected or peer unreachable.\r\n");
        fflush(stdout);
        sleep(2);
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }

    response[n] ='\0';

    // Strip trailing \r' and '\n'
    char clean_response[64];
    snprintf(clean_response, sizeof(clean_response), "%s", response);
    clean_response[strcspn(clean_response, "\r\n")] = '\0';

    // Log incoming challenge response datagram
    char reply_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &reply_addr.sin_addr, reply_ip, sizeof(reply_ip));

    char log_buffer[128];
    snprintf(log_buffer, sizeof(log_buffer), "CHALLENGE_RESPONSE payload=\"%s\"", clean_response);
    logger_log_packet("UDP", reply_ip, ntohs(reply_addr.sin_port), "0.0.0.0", local_port, log_buffer);

    if (strncmp(response, MSG_ACCEPT, strlen(MSG_ACCEPT)) == 0) {
        printf("%s ACCEPTED your challenge! You are the Mastermind.\r\n", peer->name);

        // Lock socket destination to peer's game address for bidirectional communication
        if (connect(sock, (struct sockaddr *)&reply_addr, reply_len) < 0) {
            perror("udp connect to peer");
            close(sock);
            terminal_set_raw_mode();
            return -1;
        }

        return sock;
    }
    else {
        printf("%s REJECTED your challenge.\n", peer->name);
        fflush(stdout);
        sleep(2);
        close(sock);
        terminal_set_raw_mode();
        return -1;
    }
}

int handle_incoming_challenge_udp(int udp_listen_sock, char *peer_name_out, size_t name_out_size) {
    struct sockaddr_in client_addr;
    socklen_t client_len = sizeof(client_addr);
    char buffer[64];

    // Read datagram from listening socket
    ssize_t n = recvfrom(udp_listen_sock, buffer, sizeof(buffer) - 1, 0, (struct sockaddr *)&client_addr, &client_len);
    if (n <= 0) {
        return -1;
    }
    buffer[n] = '\0';

    // Identify challenger name by matching sender IP in discovery table
    char client_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t listen_port = 0;
    if (getsockname(udp_listen_sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        listen_port = ntohs(local_addr.sin_port);
    }

    // Strip trailing whitespaces/newlines
    char clean_buffer[64];
    snprintf(clean_buffer, sizeof(clean_buffer), "%s", buffer);
    clean_buffer[strcspn(clean_buffer, "\r\n")] = '\0';

    // Log inbound UDP challenge datagram
    char log_buffer[128];
    snprintf(log_buffer, sizeof(log_buffer), "INBOUND_CHALLENGE payload=\"%s\"", clean_buffer);
    logger_log_packet("UDP", client_ip, ntohs(client_addr.sin_port), "0.0.0.0", listen_port, log_buffer);

    if (strncmp(buffer, MSG_CHALLENGE, strlen(MSG_CHALLENGE)) != 0) {
        return -1;
    }    

    char challenger_name[MAX_NAME_LEN] = "Opponent";
    int count = discovery_get_peer_count();
    for (int i = 0; i < count; i++) {
        const struct peer_info *peer = discovery_get_peer(i);
        if (peer && strcmp(peer->ip, client_ip) == 0) {
            snprintf(challenger_name, sizeof(challenger_name), "%s", peer->name);
            break;
        }
    }

    if (peer_name_out && name_out_size > 0) {
        snprintf(peer_name_out, name_out_size, "%s", challenger_name);
    }

    // Discard any keystrokes lingering from discovery mode
    tcflush(STDIN_FILENO, TCIFLUSH);

    // Use \r\n so raw terminal returns to column 0
    printf("\r\n\r\n[Cost-Cutting UDP] You received a challenge from %s! Accept? (yes/no): ", challenger_name);
    fflush(stdout);

    // Interactive prompt loop with 10-second timeout
    struct pollfd pfds[1];
    pfds[0].fd = STDIN_FILENO;
    pfds[0].events = POLLIN;

    char ans[32];
    int ans_len = 0;
    double start_time = get_monotonic_time();

    while (1) {
        double elapsed = get_monotonic_time() - start_time;
        int remaining_ms = (int)((10.0 - elapsed) * 1000.0);

        // Check if deadline passed before poll
        if (remaining_ms <= 0) {
            printf("\r\nChallenge timed out waiting for input.\r\n");
            fflush(stdout);
            sleep(2); // Give the user a moment to see timeout status
            break;
        }

        int result = poll(pfds, 1, remaining_ms);
        if (result <= 0) {
            if (result < 0 && errno == EINTR) {
                continue;
            }

            // Handle true poll timeout (result == 0) so the message prints
            if (result == 0) {
                printf("\r\nChallenge timed out waiting for input.\r\n");
                fflush(stdout);
                sleep(2);
            }

            break;
        }

        // Process typed user input character-by-character in raw mode
        if (pfds[0].revents & POLLIN) {
            char ch;
            ssize_t b = read(STDIN_FILENO, &ch, 1);
            if (b <= 0) {
                break;
            }

            if (ch == '\n' || ch == '\r') {
                // Ignore accidental empty Enter presses
                if (ans_len == 0) {
                    continue;
                }

                ans[ans_len] = '\0';
                putchar('\r');
                putchar('\n');
                fflush(stdout);

                for (int i = 0; ans[i]; i++) {
                    ans[i] = (char)tolower((unsigned char)ans[i]);
                }

                if (strcmp(ans, "yes") == 0 || strcmp(ans, "y") == 0) {
                    // Create dedicated game socket connected directly to challenger
                    int game_sock = socket(AF_INET, SOCK_DGRAM, 0);
                    if (game_sock < 0) {
                        perror("game_sock socket");
                        terminal_set_raw_mode();
                        return -1;
                    }

                    if(connect(game_sock, (struct sockaddr *)&client_addr, client_len) < 0) {
                        perror("game_sock connect");
                        close(game_sock);
                        terminal_set_raw_mode();
                        return -1;
                    }

                    uint16_t game_port = 0;
                    if (getsockname(game_sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
                        game_port = ntohs(local_addr.sin_port);
                    }

                    // Log outgoing UDP accept
                    logger_log_packet("UDP", "0.0.0.0", game_port, client_ip, ntohs(client_addr.sin_port), "MSG_ACCEPT");

                    // Reply ACCEPT from the newly allocated game socket
                    send(game_sock, MSG_ACCEPT, strlen(MSG_ACCEPT), 0);
                    printf("You accepted! You are the Codebreaker.\r\n");
                    terminal_reset_mode();
                    return game_sock;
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
            else if (ans_len < (int)sizeof(ans) - 1 && ch >= 32 && ch <= 126) {
                ans[ans_len++] = ch;
                putchar(ch);
                fflush(stdout);
            }
        }
    }

    // Log outgoing UDP reject
    logger_log_packet("UDP", "0.0.0.0", listen_port, client_ip, ntohs(client_addr.sin_port), "MSG_REJECT");

    // Send rejection back to challenger if rejected or timed out
    sendto(udp_listen_sock, MSG_REJECT, strlen(MSG_REJECT), 0, (struct sockaddr *)&client_addr, client_len);
    sleep(1);
    terminal_set_raw_mode();
    return -1;
}