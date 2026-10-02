#ifndef DISCOVERY_H
#define DISCOVERY_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "protocol.h"

// Initialises UDP broadcast socket with SO_BROADCAST and SO_REUSEADDR
int discovery_init(uint16_t broadcast_port);

// Sends broadcast announcement with magic identifier, player name, and listen port
void discovery_broadcast_send(int udp_sock, uint16_t broadcast_port, const char *name, uint16_t listen_port);

// Receives broadcast packet, extracts source IP via recvfrom(), and records valid peers
void discovery_handle_packet(int udp_sock, const char *my_name, uint16_t my_listen_port);

// Access peer count for debugging
int discovery_get_peer_count(void);

// Access peer list for debugging
const struct peer_info *discovery_get_peers(void);

#endif