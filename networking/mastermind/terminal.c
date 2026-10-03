#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <termios.h>
#include <time.h>
#include "terminal.h"

static struct termios orig_termios;

static int term_is_raw = 0;

void terminal_reset_mode(void) {
    if (term_is_raw) {
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
        tcflush(STDIN_FILENO, TCIFLUSH);
        term_is_raw = 0;
    }
}

void terminal_set_raw_mode(void) {
    if (tcgetattr(STDIN_FILENO, &orig_termios) < 0) {
        perror("tcgetattr");
        return;
    }
    atexit(terminal_reset_mode);

    struct termios raw = orig_termios;
    // Disable canonical mode and echo so characters are handled immediately
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) {
        perror("tcsetattr");
        return;
    }

    term_is_raw = 1;
}

double get_monotonic_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}