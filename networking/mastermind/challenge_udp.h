#ifndef CHALLENGE_UDP_H
#define CHALLENGE_UDP_H

#include <stdint.h>
#include <stddef.h>

#define MAX_PORT_BIND_ATTEMPTS 100

struct peer_info;

// Creates, configures, and binds a listening UDP datagram socket for cost-cutting handshake requests
int setup_udp_listener(uint16_t *port_out);

// Dispatches a challenge datagram to a peer and establishes a connected UDP socket upon acceptance
int initiate_challenge_udp(const struct peer_info *peer);

// Receives a UDP challenge datagram, prompts the user, and returns a connected game socket if accepted
int handle_incoming_challenge_udp(int udp_listen_sock, char *peer_name_out, size_t name_out_size);

#endif