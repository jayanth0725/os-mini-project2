#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "protocol.h"
#include "discovery.h"
#include "terminal.h"
#include "challenge.h"
#include "session.h"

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

    enum { POLL_DISCOVERY = 0, POLL_TCP, POLL_STDIN, POLL_COUNT };
    struct pollfd pfds[POLL_COUNT];

    pfds[POLL_DISCOVERY].fd = discovery_sock;
    pfds[POLL_DISCOVERY].events = POLLIN;

    pfds[POLL_TCP].fd = tcp_listen_sock;
    pfds[POLL_TCP].events = POLLIN;

    pfds[POLL_STDIN].fd = STDIN_FILENO;
    pfds[POLL_STDIN].events = POLLIN;

    // Main program loop: alternates between Discovery and Gameplay
    while (1) {
        terminal_set_raw_mode();

        char input_buffer[128] = {0};
        int input_len = 0;
        discovery_render_table(input_buffer);

        double last_broadcast = -BROADCAST_INTERVAL_SEC;
        double last_evict_check = 0;
        int game_sock = -1;
        int is_mastermind = 0;
        char opponent_name[MAX_NAME_LEN] = "Opponent";

        // Discovery mode event loop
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

            // Inbound TCP match connection requests
            if (pfds[POLL_TCP].revents & POLLIN) {
                struct sockaddr_in client_addr;
                socklen_t clen = sizeof(client_addr);
                int peer_fd = accept(tcp_listen_sock, (struct sockaddr *)&client_addr, &clen);
                if (peer_fd >= 0) {
                    char client_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));

                    // Clear active input line buffer before the prompt takes over
                    input_len = 0;
                    input_buffer[0] = '\0';

                    int accepted_sock = handle_incoming_challenge(peer_fd, client_ip, opponent_name, sizeof(opponent_name));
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
                            snprintf(opponent_name, sizeof(opponent_name), "%s", target->name);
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
                        terminal_reset_mode();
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

        // Run Gameplay
        if(game_sock >= 0) {
            terminal_reset_mode();

            if (is_mastermind) {
                play_as_mastermind(game_sock, opponent_name);
            }
            else {
                play_as_codebreaker(game_sock, opponent_name);
            }
            
            close(game_sock);
            game_sock = -1;
        }
    }

    close(discovery_sock);
    close(tcp_listen_sock);
    return EXIT_SUCCESS;
}