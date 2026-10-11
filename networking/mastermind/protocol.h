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

// Cost Cutting Reliable UDP Definitions

#define CC_CHUNK_SIZE 4             // 4-byte payload forces multi-chunk pipelining
#define CC_MAX_CHUNKS 64
#define CC_RETRANS_TIMEOUT_SEC 0.1  // 100ms individual retransmission timer
#define CC_MAX_RETRIES 50           // 50 retries * 0.1s = 5s sender timeout

enum cc_pkt_type {
    PKT_TYPE_DATA = 1,
    PKT_TYPE_ACK = 2
};

// Data Chunk Packet (24 bytes packed)
struct __attribute__((packed)) mm_data_pkt {
    char magic[MM_MAGIC_LEN];   // "MMND"
    uint8_t pkt_type;           // PKT_TYPE_DATA
    uint8_t reserved;
    uint16_t length;            // Payload length (htons)
    uint32_t msg_id;            // Monotonic message identifier (htonl)
    uint32_t seq_num;           // Chunk sequence index: 0 .. total_chunks - 1 (htonl)
    uint32_t total_chunks;      // Total chunk count for message (htonl)
    char payload[CC_CHUNK_SIZE];
};

// ACK Packet (14 bytes packed)
struct __attribute__((packed)) mm_ack_pkt {
    char magic[MM_MAGIC_LEN];   // "MMND"
    uint8_t pkt_type;           // PKT_TYPE_ACK
    uint8_t reserved;
    uint32_t msg_id;            // Matching message identifier (htonl)
    uint32_t ack_seq_num;       // Acknowledged chunk sequence index (htonl)
};

#endif