#ifndef CHALLENGE_H
#define CHALLENGE_H

#include <stdint.h>

#define MAX_PORT_BIND_ATTEMPTS 100

struct peer_info;

// Creates, configures, and binds a listening TCP socket, auto-incrementing the port on conflict
int setup_tcp_listener(uint16_t *port_out);

// Connects to a peer over TCP and executes the challenge handshake to initiate a match
int initiate_challenge(const struct peer_info *peer);

// Processes an incoming TCP challenge request, identifies the challenger, and prompts the local user to accept or reject
int handle_incoming_challenge(int peer_fd, const char *peer_ip, char *peer_name_out, size_t name_out_size);

#endif