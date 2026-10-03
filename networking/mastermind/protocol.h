#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <time.h>
#include <netinet/in.h>

#define MM_MAGIC "MMND"
#define MM_MAGIC_LEN 4

#define DEFAULT_BROADCAST_PORT 9099
#define BROADCAST_INTERVAL_SEC 2

#define MAX_NAME_LEN 32
#define MAX_PEERS 64

#define MSG_CHALLENGE "CHALLENGE\n"
#define MSG_ACCEPT "ACCEPT\n"
#define MSG_REJECT "REJECT\n"

// Broadcast packet structure (4-byte magic, player name, listening port)
struct __attribute__((packed)) mm_broadcast_pkt {
    char magic[MM_MAGIC_LEN];
    char player_name[MAX_NAME_LEN];
    uint16_t listen_port; // Stored in network byte order (htons)
};

// Internal representation of discovered peers
struct peer_info {
    char name[MAX_NAME_LEN];
    char ip[INET_ADDRSTRLEN];
    uint16_t port;
    time_t last_seen;
};

#endif