#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/time.h>
#include <time.h>
#include "logger.h"

// Global logging state
static bool s_logging_enabled = false;

// Global persistent file pointer
static FILE *s_log_file = NULL;

void logger_init(bool enabled) {
    s_logging_enabled = enabled;
    
    if (s_logging_enabled) {
        // Open log file in append mode: creates file if missing, preserves past logs if present
        s_log_file = fopen("log.txt", "a");
        if (!s_log_file) {
            perror("fopen log.txt");
            s_logging_enabled = false;
        }
    }
}

void logger_close(void) {
    // Flush remaining buffered stream output and cleanly release file descriptor
    if (s_log_file) {
        fflush(s_log_file);
        fclose(s_log_file);
        s_log_file = NULL;
    }
}

bool logger_is_enabled(void) {
    return s_logging_enabled;
}

void logger_log_packet(const char *protocol, const char *src_ip, uint16_t src_port, const char *dest_ip, uint16_t dest_port, const char *message) {
    if (!s_logging_enabled || !s_log_file) {
        return;
    }

    char time_buffer[30];
    struct timeval tv;
    time_t current_time;

    // Obtain current clock time with microsecond resolution
    gettimeofday(&tv, NULL);
    current_time = tv.tv_sec;

    // Format human-readable data and time (YYY-MM-DD HH:MM:SS)
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", localtime(&current_time));

    // Format entry including microsecond timestamp, protocol , source, destination, and message
    fprintf(s_log_file, "[%s.%06ld] [LOG] [%s] %s:%u -> %s:%u - %s\n", time_buffer, tv.tv_usec, protocol, src_ip ? src_ip : "0.0.0.0", src_port, dest_ip ? dest_ip : "0.0.0.0", dest_port, message ? message : "");

    // Immediately flush output buffer so entries survive sudden crashes or termiantions
    fflush(s_log_file);
}