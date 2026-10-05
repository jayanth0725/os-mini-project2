#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "game.h"

// ANSI Colour Codes
#define COLOUR_RESET "\033[0m"
#define COLOUR_GREEN "\033[32m"     // 'x'
#define COLOUR_YELLOW "\033[33m"    // 'o'
#define COLOUR_RED "\033[31m"       // '-'

void game_init(struct game_board *board, bool is_mastermind, const char *secret) {
    if (!board) {
        return;
    }

    memset(board, 0, sizeof(*board));
    board->is_mastermind = is_mastermind;
    board->round_count = 0;

    if (secret && strlen(secret) == SEQUENCE_LEN) {
        snprintf(board->secret, sizeof(board->secret), "%s", secret);
    }
    else {
        snprintf(board->secret, sizeof(board->secret), "*****");
    }
}

bool game_validate_sequence(const char *seq) {
    if (!seq || strlen(seq) != SEQUENCE_LEN) {
        return false;
    }

    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (!isdigit((unsigned char)seq[i])) {
            return false;
        }
    }

    return true;
}

bool game_validate_feedback(const char *fb) {
    if (!fb || strlen(fb) != SEQUENCE_LEN) {
        return false;
    }

    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (fb[i] != 'x' && fb[i] != 'o' && fb[i] != '-') {
            return false;
        }
    }

    return true;
}

void game_compute_feedback(const char *secret, const char *guess, char *feedback_out) {
    if (!secret || !guess || !feedback_out) {
        return;
    }

    bool secret_matched[SEQUENCE_LEN] = {false};
    bool guess_matched[SEQUENCE_LEN] = {false};
    
    int red_count = 0;
    int white_count = 0;

    // First pass: detect exact position matches ('x')
    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (guess[i] == secret[i]) {
            red_count++;
            secret_matched[i] = true;
            guess_matched[i] = true;
        }
    }

    // Second pass: detect right digit in wrong position ('o')
    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (guess_matched[i]) {
            continue;
        }

        for (int j = 0; j < SEQUENCE_LEN; j++) {
            if (!secret_matched[j] && guess[i] == secret[j]) {
                white_count++;
                secret_matched[j] = true;
                break;
            }
        }
    }

    // Mastermind rule: pegs are reported out-of-order ('x', then 'o' then '-')
    int idx = 0;

    for (int i = 0; i < red_count; i++) {
        feedback_out[idx++] = 'x';
    }

    for (int i = 0; i < white_count; i++) {
        feedback_out[idx++] = 'o';
    }

    while (idx < SEQUENCE_LEN) {
        feedback_out[idx++] = '-';
    }

    feedback_out[SEQUENCE_LEN] = '\0';
}

bool game_is_winning_feedback(const char *feedback) {
    if (!feedback) {
        return false;
    }

    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (feedback[i] != 'x') {
            return false;
        }
    }

    return true;
}

// Helper function: prints the feedback pegs in the required colours using the ANSI colour codes
static void print_coloured_pegs(const char *fb) {
    for (int i = 0; i < SEQUENCE_LEN && fb[i] != '\0'; i++) {
        switch (fb[i]) {
            case 'x':
                printf("%s%c%s", COLOUR_GREEN, fb[i], COLOUR_RESET);
                break;
            case 'o':
                printf("%s%c%s", COLOUR_YELLOW, fb[i], COLOUR_RESET);
                break;
            case '-':
                printf("%s%c%s", COLOUR_RED, fb[i], COLOUR_RESET);
                break;
            default:
                putchar(fb[i]);
                break;
        }
    }
}

void game_render_board(const struct game_board *board) {
    if (!board) {
        return;
    }

    // Clear terminal screen and move cursor to top-left
    printf("\033[H\033[J");

    // Render all 12 rounds
    for (int i = 0; i < MAX_ROUNDS; i++) {
        if (i < board->round_count) {
            printf("%s  ", board->rounds[i].guess);
            print_coloured_pegs(board->rounds[i].feedback);
            printf("\n");
        }
        else {
            printf("*****  *****\n");
        }
    }

    printf("-----\n");
    printf("%s\n",board->secret);
    fflush(stdout);
}
