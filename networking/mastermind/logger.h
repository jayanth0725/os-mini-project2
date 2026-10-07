#ifndef LOGGER_H
#define LOGGER_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// Initialise logger if --log was passed
void logger_init(bool enabled);

// Close logger file descriptor if opened
void logger_close(void);

// Query whether logging is active
bool logger_is_enabled(void);

// Log a packet with both source and destination endpoints
void logger_log_packet(const char *protocol, const char *src_ip, uint16_t src_port, const char *dest_ip, uint16_t dest_port, const char *message);

#endif