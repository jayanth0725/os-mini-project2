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

// Evicts entries older than 5 seconds and compacts peer table
int discovery_evict_expired_peers(void);

// Receives broadcast packet, extracts source IP via recvfrom(), and records valid peers. Returns 1 if any peer was added/updated.
int discovery_handle_packet(int udp_sock, const char *my_name, uint16_t my_listen_port);

// Clears screen and renders discovery table, reprompting current typed buffer
void discovery_render_table(const char *current_input);

// Access peer count for debugging
int discovery_get_peer_count(void);

// Access peer list for debugging
const struct peer_info *discovery_get_peer(int index_0_based);

#endif