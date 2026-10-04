#ifndef GAME_H
#define GAME_H

#include <stdbool.h>

#define SEQUENCE_LEN 5
#define MAX_ROUNDS 12

// Status codes returned by gameplay functions
typedef enum {
    GAME_RESULT_VICTORY,        // Codebreaker found the sequence
    GAME_RESULT_DEFEAT,         // 12 rounds exhausted without discovering sequence
    GAME_RESULT_DISCONNECT,     // Peer disconnected / socket closed unexpectedly 
    GAME_RESULT_ERROR           // Fatal system or socket error   
} game_result_t;

// Each round records the 5-digit guess and the 5-character feedback
struct round_entry {
    char guess[SEQUENCE_LEN + 1];
    char feedback[SEQUENCE_LEN + 1];
};

// Represents the full board and round state for either player
struct game_board {
    struct round_entry rounds[MAX_ROUNDS];
    int round_count;
    char secret[SEQUENCE_LEN + 1]; // Mastermind: real digits; Codebreaker: "*****" until game over
    bool is_mastermind;
};

// Initialises the board state
void game_init(struct game_board *board, bool is_mastermind, const char *secret);

// Sequence validation: verifies length is strictly 5 and characters are digits '0'-'9'
bool game_validate_sequence(const char *seq);

// Feedback validation: verifies length is strictly and characters a re 'x', 'o', or '-'
bool game_validate_feedback(const char *fb);

// Computes the canonical Masterming feedback pegs ('x', 'o', '-') out-of-order. Can be used to auto-generate feedback or ensure fair play.
void game_compute_feedback(const char *secret, const char *guess, char *feedback_out);

// Checks if the given feedback string matches all correct digits ('x')
bool game_is_winning_feedback(const char *feedback);

// Renders the board with ANSI coloured pegs ('x': Green, 'o': Yellow, '-': Red)
void game_render_board(const struct game_board *board);

// Mastermind: sets secret code, receives quesses, returns feedback, reveals secret upon finish
game_result_t play_as_mastermind(int game_sock, const char *peer_name);

// Codebreaker: display blank board, inputs guesses, receives feedback, reveals secret upon finish
game_result_t play_as_codebreaker(int game_sock, const char *peer_name);

#endif