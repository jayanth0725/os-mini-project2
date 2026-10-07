#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <time.h>
#include <signal.h>
#include "terminal.h"

static struct termios orig_termios;

static int term_initialised = 0;

static int term_is_raw = 0;

static void terminal_signal_handler(int sig) {
    (void)sig;
    terminal_reset_mode();
    _exit(EXIT_SUCCESS);
}

void terminal_reset_mode(void) {
    // Check term_initialised so tcsettattr is always called even if the process was interrupted outside of raw mode
    if (term_initialised) {
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
        tcflush(STDIN_FILENO, TCIFLUSH);
        term_is_raw = 0;
    }
}

void terminal_install_signal_handlers(void) {
    if (!term_initialised) {
        if (tcgetattr(STDIN_FILENO, &orig_termios) == 0) {
            term_initialised = 1;
        }
    }

    atexit(terminal_reset_mode);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = terminal_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);
}

void terminal_set_raw_mode(void) {
    if (!term_initialised) {
        if (tcgetattr(STDIN_FILENO, &orig_termios) < 0) {
            perror("tcgetattr");
            return;
        }

        term_initialised = 1;
    }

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