#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "protocol.h"
#include "transport.h"
#include "terminal.h"
#include "logger.h"

static bool s_cost_cutting = false;

static uint32_t s_msg_seq_id = 1;

static uint32_t s_last_received_msg_id = 0;

void transport_set_cost_cutting(bool enabled) {
    s_cost_cutting = enabled;
}

bool transport_is_cost_cutting(void) {
    return s_cost_cutting;
}

void transport_reset_session(void) {
    s_msg_seq_id = 1;
    s_last_received_msg_id = 0;
}

// Standard TCP I/O

static bool tcp_send_all(int sock, const void *buffer, size_t len) {
    // Extract peer IP and port for logging
    struct sockaddr_in peer;
    socklen_t payload_len = sizeof(peer);
    char peer_ip[INET_ADDRSTRLEN] = "unknown";
    uint16_t peer_port = 0;
    if (getpeername(sock, (struct sockaddr *)&peer, &payload_len) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
        peer_port = ntohs(peer.sin_port);
    }

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    // Calculate payload length without trailing '\t' or '\n'
    size_t print_len = len;
    while (print_len > 0 && (((const char *)buffer)[print_len - 1] == '\n' || ((const char *)buffer)[print_len - 1] == '\r')) {
        print_len--;
    }

    if (print_len > 32) {
        print_len = 32;
    }

    // Log outgoing TCP line data
    char log_buffer[256];
    snprintf(log_buffer, sizeof(log_buffer), "DATA_LINE len=%zu payload=\"%.*s\"", len, (int)print_len, (const char *)buffer);
    logger_log_packet("TCP", "0.0.0.0", local_port, peer_ip, peer_port, log_buffer);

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

static ssize_t tcp_recv_line(int sock, char *buffer, size_t max_len) {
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

    // Extract peer info and log incoming TCP line
    struct sockaddr_in peer;
    socklen_t payload_len = sizeof(peer);
    char peer_ip[INET_ADDRSTRLEN] = "unknown";
    uint16_t peer_port = 0;
    if (getpeername(sock, (struct sockaddr *)&peer, &payload_len) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
        peer_port = ntohs(peer.sin_port);
    }

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    char log_buffer[256];
    snprintf(log_buffer, sizeof(log_buffer), "DATA_LINE len=%zu payload=\"%s\"", total, buffer);
    logger_log_packet("TCP", peer_ip, peer_port, "0.0.0.0", local_port, log_buffer);

    return (ssize_t)total;
}

// Reliable UDP Pipelined Transport

struct chunk_tracker {
    struct mm_data_pkt pkt;
    size_t pkt_len;
    bool is_acked;
    double last_sent_time;
    int retries;
};

static bool udp_reliable_send(int sock, const void *buffer, size_t len) {
    if (len == 0) {
        return true;
    }

    uint32_t total_chunks = (uint32_t)((len + CC_CHUNK_SIZE - 1) / CC_CHUNK_SIZE);
    if (total_chunks > CC_MAX_CHUNKS) {
        return false;
    }

    // Extract connected peer info for logging
    struct sockaddr_in peer;
    socklen_t payload_len = sizeof(peer);
    char peer_ip[INET_ADDRSTRLEN] = "unknown";
    uint16_t peer_port = 0;
    if (getpeername(sock, (struct sockaddr *)&peer, &payload_len) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
        peer_port = ntohs(peer.sin_port);
    }

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    struct chunk_tracker tracker[CC_MAX_CHUNKS];
    memset(tracker, 0, sizeof(tracker));

    uint32_t curr_msg_id = s_msg_seq_id++;
    const char *data_ptr = (const char *)buffer;
    size_t bytes_remaining = len;

    // Serialise all chunks
    for(uint32_t i = 0; i < total_chunks; i++) {
        size_t chunk_len = (bytes_remaining > CC_CHUNK_SIZE) ? CC_CHUNK_SIZE : bytes_remaining;

        memcpy(tracker[i].pkt.magic, MM_MAGIC, MM_MAGIC_LEN);
        tracker[i].pkt.pkt_type = PKT_TYPE_DATA;
        tracker[i].pkt.reserved = 0;
        tracker[i].pkt.length = htons((uint16_t)chunk_len);
        tracker[i].pkt.msg_id = htonl(curr_msg_id);
        tracker[i].pkt.seq_num = htonl(i);
        tracker[i].pkt.total_chunks = htonl(total_chunks);
        memcpy(tracker[i].pkt.payload, data_ptr, chunk_len);

        tracker[i].pkt_len = sizeof(struct mm_data_pkt) - CC_CHUNK_SIZE + chunk_len;
        tracker[i].is_acked = false;
        tracker[i].retries = 0;

        data_ptr += chunk_len;
        bytes_remaining -= chunk_len;
    }

    // Initial burst: send all N chunks without waiting for ACKs
    double now = get_monotonic_time();
    for (uint32_t i = 0; i < total_chunks; i++) {
        // Log each outbound data chunk
        char log_buffer[256];
        snprintf(log_buffer, sizeof(log_buffer), "DATA_CHUNK msg_id=%u seq=%u/%u len=%zu", curr_msg_id, i + 1, total_chunks, tracker[i].pkt_len);
        logger_log_packet("UDP", "0.0.0.0", local_port, peer_ip, peer_port, log_buffer);

        send(sock, &tracker[i].pkt, tracker[i].pkt_len, 0);
        tracker[i].last_sent_time = now;
    }

    // Event loop: poll with 10ms slice and inspect individual 0.1s timers
    uint32_t acked_count = 0;
    struct pollfd pfd = { 
        .fd = sock,
        .events = POLLIN,
        .revents = 0
    };

    while (acked_count < total_chunks) {
        int result = poll(&pfd, 1, 10);
        now = get_monotonic_time();

        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }

            return false;
        }

        if (result > 0 && (pfd.revents & POLLIN)) {
            struct mm_ack_pkt ack;
            ssize_t n = recv(sock, &ack, sizeof(ack), 0);
            if (n >= (ssize_t)sizeof(struct mm_ack_pkt)) {
                if (memcmp(ack.magic, MM_MAGIC, MM_MAGIC_LEN) == 0 && ack.pkt_type == PKT_TYPE_ACK && ntohl(ack.msg_id) == curr_msg_id) {
                    uint32_t ack_seq = ntohl(ack.ack_seq_num);

                    // Log incoming ACK
                    char log_buffer[128];
                    snprintf(log_buffer, sizeof(log_buffer), "ACK msg_id=%u seq=%u", curr_msg_id, ack_seq);
                    logger_log_packet("UDP", peer_ip, peer_port, "0.0.0.0", local_port, log_buffer);

                    if (ack_seq < total_chunks && !tracker[ack_seq].is_acked) {
                        tracker[ack_seq].is_acked = true;
                        acked_count++;
                    }
                }
            }
        }

        // Retransmit any chunk unacknowledged for >= 0.1 seconds
        for (uint32_t i = 0; i < total_chunks; i++) {
            if (!tracker[i].is_acked) {
                if ((now - tracker[i].last_sent_time) >= CC_RETRANS_TIMEOUT_SEC) {
                    if (tracker[i].retries >= CC_MAX_RETRIES) {
                        return false; // Disconnection declared after 50 retries (5.0s)
                    }

                    // Log retransmission
                    char log_buffer[256];
                    snprintf(log_buffer, sizeof(log_buffer), "RETRANSMIT_CHUNK msg_id=%u seq=%u/%u retry=%d", curr_msg_id, i + 1, total_chunks, tracker[i].retries + 1);
                    logger_log_packet("UDP", "0.0.0.0", local_port, peer_ip, peer_port, log_buffer);
                    
                    send(sock, &tracker[i].pkt, tracker[i].pkt_len, 0);
                    tracker[i].last_sent_time = now;
                    tracker[i].retries++;
                }
            }
        }
    }

    return true;
}

static ssize_t udp_reliable_recv_line(int sock, char *buffer, size_t max_len) {
    // Extract connected peer info for logging incoming/outgoing UDP datagrams
    struct sockaddr_in peer;
    socklen_t payload_len = sizeof(peer);
    char peer_ip[INET_ADDRSTRLEN] = "unknown";
    uint16_t peer_port = 0;
    if (getpeername(sock, (struct sockaddr *)&peer, &payload_len) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
        peer_port = ntohs(peer.sin_port);
    }

    // Extract local port for logging
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    uint16_t local_port = 0;
    if (getsockname(sock, (struct sockaddr *)&local_addr, &local_len) == 0) {
        local_port = ntohs(local_addr.sin_port);
    }

    bool received[CC_MAX_CHUNKS] = {false};
    char chunks[CC_MAX_CHUNKS][CC_CHUNK_SIZE];
    uint16_t chunk_lens[CC_MAX_CHUNKS] = {0};

    int total_chunks = -1;
    int received_count = 0;
    uint32_t active_msg_id = 0;
    bool msg_started = false;

    struct pollfd pfd = {
        .fd = sock,
        .events = POLLIN,
        .revents = 0
    };
    double last_packet_time = get_monotonic_time();

    const ssize_t header_size = (ssize_t)(sizeof(struct mm_data_pkt) - CC_CHUNK_SIZE);

    while (1) {
        double now = get_monotonic_time();

        // Peer crashed/stalled mid-chunk burst
        if (msg_started && (now - last_packet_time) >= 15.0) {
            return 0; // Disconnected
        }

        // Peer process terminated (SIGINT / ^C) or walked away between turns
        if (!msg_started && (now - last_packet_time) >= 30.0) {
            return 0; // Disconnected
        }

        int result = poll(&pfd, 1, 100);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }

            return -1;
        }

        if (result > 0 && (pfd.revents & POLLIN)) {
            struct mm_data_pkt data;
            ssize_t n = recv(sock, &data, sizeof(data), 0);

            if (n < (ssize_t)(sizeof(struct mm_data_pkt) - CC_CHUNK_SIZE)) {
                continue;
            }

            if (memcmp(data.magic, MM_MAGIC, MM_MAGIC_LEN) != 0 || data.pkt_type != PKT_TYPE_DATA) {
                continue;
            }

            uint32_t msg_id = ntohl(data.msg_id);
            uint32_t seq_num = ntohl(data.seq_num);
            uint32_t pkt_total_chunks = ntohl(data.total_chunks);
            uint16_t payload_len = ntohs(data.length);

            // Ensure payload_len is valid and does not exceed actual received bytes (n)
            if (payload_len > CC_CHUNK_SIZE || n < header_size + (ssize_t)payload_len) {
                continue;
            }

            // Log inbound UDP data chunk
            char log_buffer[256];
            snprintf(log_buffer, sizeof(log_buffer), "DATA_CHUNK msg_id=%u seq=%u/%u len=%u", msg_id, seq_num + 1, pkt_total_chunks, payload_len);
            logger_log_packet("UDP", peer_ip, peer_port, "0.0.0.0", local_port, log_buffer);

            // Acknowledge immediately referencing chunk sequence number
            struct mm_ack_pkt ack;
            memcpy(ack.magic, MM_MAGIC, MM_MAGIC_LEN);
            ack.pkt_type = PKT_TYPE_ACK;
            ack.reserved = 0;
            ack.msg_id = htonl(msg_id);
            ack.ack_seq_num = htonl(seq_num);

            // Log outbound ACK
            snprintf(log_buffer, sizeof(log_buffer), "ACK msg_id=%u seq=%u", msg_id, seq_num);
            logger_log_packet("UDP", "0.0.0.0", local_port, peer_ip, peer_port, log_buffer);

            send(sock, &ack, sizeof(ack), 0);

            // Ignore redundant packets from previously completed messages
            if (msg_id <= s_last_received_msg_id) {
                continue;
            }

            if (pkt_total_chunks == 0 || pkt_total_chunks > CC_MAX_CHUNKS || seq_num >= pkt_total_chunks || payload_len > CC_CHUNK_SIZE) {
                continue;
            }

            if (!msg_started) {
                msg_started = true;
                active_msg_id = msg_id;
                total_chunks = (int)pkt_total_chunks;
            }
            else if (msg_id != active_msg_id) {
                continue;
            }

            last_packet_time = get_monotonic_time();

            // Store chunk payload if not already marked received
            if (!received[seq_num]) {
                memcpy(chunks[seq_num], data.payload, payload_len);
                chunk_lens[seq_num] = payload_len;
                received[seq_num] = true;
                received_count++;
            }

            // Assembly once all distinct chunks are collected
            if (total_chunks > 0 && received_count == total_chunks) {
                // Send a continuous batch of ACKs so sender unblocks before receiver waits for STDIN
                for (int i = 0; i < total_chunks; i++) {
                    ack.ack_seq_num = htonl(i);
                    send(sock, &ack, sizeof(ack), 0);
                }

                s_last_received_msg_id = active_msg_id;
                size_t out_len = 0;
                bool finished = false;

                for (int i = 0; i < total_chunks && !finished; i++) {
                    for (uint16_t j = 0; j < chunk_lens[i]; j++) {
                        char ch = chunks[i][j];
                        if (ch == '\n') {
                            finished = true;
                            break;
                        }

                        if (ch != '\r' && out_len < max_len - 1)  {
                            buffer[out_len ++] = ch;
                        }
                    }
                }

                buffer[out_len] = '\0';
                return (ssize_t)out_len;
            }
        }
    }
}

// Public Dispatch Interfaces

bool transport_send_all(int sock, const void *buffer, size_t len) {
    if (s_cost_cutting) {
        return udp_reliable_send(sock, buffer, len);
    }

    return tcp_send_all(sock, buffer, len);
}

ssize_t transport_recv_line(int sock, char *buffer, size_t max_len) {
    if (s_cost_cutting) {
        return udp_reliable_recv_line(sock, buffer, max_len);
    }

    return tcp_recv_line(sock, buffer, max_len);
}