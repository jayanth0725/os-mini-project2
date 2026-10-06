#ifndef TRANSPORT_H
#define TRANSPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// Toggles between standard TCP streaming and reliable UDP chunking for the transport layer
void transport_set_cost_cutting(bool enabled);

// Returns true if cost cutting mode is active and datagrams are being used instead of TCP
bool transport_is_cost_cutting(void);

// Resets internal message identifiers and reciever state counters between game sessions
void transport_reset_session(void);

// Sends exactly len bytes over the socket descriptor. Handles partial writes, EINTR, and EAGAIN.
bool transport_send_all(int sock, const void *buffer, size_t len);

// Reads a line or exactly fixed payload terminated by '\n'. Returns: > 0 (bytes read), 0 (peer disconnect), < 0 (socket error).
ssize_t transport_recv_line(int sock, char *buffer, size_t max_len);

#endif
