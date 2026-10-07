#ifndef TERMINAL_H
#define TERMINAL_H

// Installs exit and signal handlers (SIGINT, SIGTERM) to protect terminal state
void terminal_install_signal_handlers(void);

// Puts stdin into non-canonical, non-echoing raw mode to capture keystrokes immediately
void terminal_set_raw_mode(void);

// Restores stdin to its original canonical terminal settings and flushes pending input
void terminal_reset_mode(void);

// Returns the current monotonic clock time in seconds with sub-second precision
double get_monotonic_time(void);

#endif