#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "discovery.h"
#include "protocol.h"
#include "logger.h"

static struct peer_info peer_table[MAX_PEERS];

static int peer_count = 0;

int discovery_init(uint16_t broadcast_port) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("discovery socket");
        return -1;
    }

    int broadcast_enable = 1;

    // Enable SO_REUSEADDR / SO_REUSEPORT so multiple local processes can bind to the discovery port
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &broadcast_enable, sizeof(broadcast_enable)) < 0) {
        perror("setsockopt SO_REUSEADDR");
        close(sock);
        return -1;
    }

#ifdef SO_REUSEPORT
    // Enable SO_REUSEPORT if supported by the platform
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &broadcast_enable, sizeof(broadcast_enable)) < 0) {
        perror("setsockopt SO_REUSEPORT");
        close(sock);
        return -1;
    }
#endif

    // Enable SO_BROADCAST to allow sending broadcast datagrams
    if (setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast_enable, sizeof(broadcast_enable)) < 0) {
        perror("setsockopt SO_BROADCAST");
        close(sock);
        return -1;
    }

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(broadcast_port);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        perror("discovery bind");
        close(sock);
        return -1;
    }

    return sock;
}

void discovery_broadcast_send(int udp_sock, uint16_t broadcast_port, const char *name, uint16_t listen_port) {
    struct sockaddr_in broad_addr;
    memset(&broad_addr, 0, sizeof(broad_addr));
    broad_addr.sin_family = AF_INET;
    broad_addr.sin_port = htons(broadcast_port);
    broad_addr.sin_addr.s_addr = htonl(INADDR_BROADCAST);

    struct mm_broadcast_pkt pkt;
    memset(&pkt, 0, sizeof(pkt));
    memcpy(pkt.magic, MM_MAGIC, MM_MAGIC_LEN);
    snprintf(pkt.player_name, sizeof(pkt.player_name), "%s", name);
    pkt.listen_port = htons(listen_port);

    // Log outbound discovery broadcast datagram (src: local listen port -> dest: 255.255.255.255 : broadcast_port)
    char log_buffer[128];
    snprintf(log_buffer, sizeof(log_buffer), "BROADCAST name=\"%s\" listen_port=%u", name, listen_port);
    logger_log_packet("UDP", "0.0.0.0", listen_port, "255.255.255.255", broadcast_port, log_buffer);

    if (sendto(udp_sock, &pkt, sizeof(pkt), 0, (struct sockaddr *)&broad_addr, sizeof(broad_addr)) < 0) {
        perror("discovery sendto");
    }
}

int discovery_evict_expired_peers(void) {
    time_t now = time(NULL);
    int changed = 0;
    int i = 0;

    while (i < peer_count) {
        if (difftime(now, peer_table[i].last_seen) > 5.0) {
            // Shift subsequent entries left
            for (int j = i; j < peer_count - 1; j++) {
                peer_table[j] = peer_table[j + 1];
            }

            peer_count--;
            changed = 1;
        }
        else {
            i++;
        }
    }

    return changed;
}

int discovery_handle_packet(int udp_sock, const char *my_name, uint16_t my_listen_port) {
    struct mm_broadcast_pkt pkt;
    struct sockaddr_in sender_addr;
    socklen_t addr_len;
    int table_updated = 0;

    // Drain all available datagrams using MSG_DONTWAIT
    while (1) {
        addr_len = sizeof(sender_addr);
        ssize_t bytes = recvfrom(udp_sock, &pkt, sizeof(pkt), MSG_DONTWAIT, (struct sockaddr *)&sender_addr, &addr_len);
    
        if (bytes < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break; // Buffer fully drained
            }
            perror("recvfrom");
            break;
        }

        if (bytes < (ssize_t)sizeof(pkt)) {
            continue; // Ignore truncated packets
        }

        // Verify 4-byte magic
        if (memcmp(pkt.magic, MM_MAGIC, MM_MAGIC_LEN) != 0) {
            continue; // Ignore foreign packets
        }

        pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
        uint16_t peer_listen_port = ntohs(pkt.listen_port);
        char sender_ip[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET, &sender_addr.sin_addr, sender_ip, sizeof(sender_ip))) {
            perror("inet_ntop");
            continue;
        }

        // Log inbound discovery packet from peer
        char log_buffer[128];
        snprintf(log_buffer, sizeof(log_buffer), "BROADCAST name=\"%s\" listen_port=%u", pkt.player_name, peer_listen_port);
        logger_log_packet("UDP", sender_ip, ntohs(sender_addr.sin_port), "255.255.255.255", my_listen_port, log_buffer);

        // Skip loopback packets from self
        if (strcmp(pkt.player_name, my_name) == 0 && peer_listen_port == my_listen_port) {
            continue;
        }

        time_t now = time(NULL);
        int updated = 0;

        // Update existing peer record
        for (int i = 0; i < peer_count; i++) {
            if (strcmp(peer_table[i].ip, sender_ip) == 0 && peer_table[i].port == peer_listen_port) {
                snprintf(peer_table[i].name, sizeof(peer_table[i].name), "%s", pkt.player_name);
                peer_table[i].last_seen = now;
                updated = 1;
                table_updated = 1;
                break;
            }
        }

        // Insert new peer record using safe formatting
        if (!updated && peer_count < MAX_PEERS) {
            snprintf(peer_table[peer_count].name, sizeof(peer_table[peer_count].name), "%s", pkt.player_name);
            snprintf(peer_table[peer_count].ip, sizeof(peer_table[peer_count].ip), "%s", sender_ip);
            peer_table[peer_count].port = peer_listen_port;
            peer_table[peer_count].last_seen = now;
            peer_count++;
            table_updated = 1;
        }
    }

    return table_updated;
}

void discovery_render_table(const char *current_input) {
    time_t now = time(NULL);

    // Clear terminal screen and move cursor home
    printf("\033[H\033[J");

    printf("Players Online:\n");
    printf("%-8s %-12s %-15s %-7s %s\n", "ID", "Name", "IP Addr", "Port", "Last Seen");

    for (int i = 0; i < peer_count; i++) {
        int diff = (int)difftime(now, peer_table[i].last_seen);
        if (diff < 0) {
        diff = 0;
        }

        char last_seen_str[32];
        snprintf(last_seen_str, sizeof(last_seen_str), "%d s. ago", diff);

        printf("%-8d %-12s %-15s %-7u %s\n", i + 1, peer_table[i].name, peer_table[i].ip, peer_table[i].port, last_seen_str);
    }

    printf("____________________________________________________\n");
    printf("> %s", current_input ? current_input : "");
    fflush(stdout);
}

int discovery_get_peer_count(void) {
    return peer_count;
}

const struct peer_info *discovery_get_peer(int index_0_based) {
    if (index_0_based < 0 || index_0_based >= peer_count) {
        return NULL;
    }

    return &peer_table[index_0_based];
}