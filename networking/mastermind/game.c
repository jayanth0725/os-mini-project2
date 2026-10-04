#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <termios.h>
#include <sys/socket.h>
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

// Helper function: send exactly len bytes over the TCP socket
static bool send_all(int sock, const void *buffer, size_t len) {
    const char *ptr = (const char *)buffer;
    while (len > 0) {
        ssize_t written = send(sock, ptr, len, 0);

        if (written <= 0) {
            if (written < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }

            return false;
        }

        ptr += written;
        len -= written;
    }

    return true;
}

// Helper function: read a line or exactly fixed payload terminated by '\n'. Returns: > 0 (bytes read), 0 (peer disconnect), < 0 (socket error).
static ssize_t recv_line(int sock, char *buffer, size_t max_len) {
    size_t total = 0;
    while (total < max_len - 1) {
        char ch;
        ssize_t n = recv(sock, &ch, 1, 0);

        if (n == 0) {
            return 0; // Remote closed connection
        }

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }

            return -1; // Socket error
        }

        if (ch == '\n') {
            break;
        }

        if (ch != '\r') {
            buffer[total++] = ch;
        }
    }

    buffer[total] = '\0';
    return (ssize_t)total;
}

// Helper function: input prompt with sequence validation
static void get_valid_sequence(const char *prompt, char *out_seq) {
    char line[128];
    while (1) {
        printf("%s", prompt);
        fflush(stdout);
        tcflush(STDIN_FILENO, TCIFLUSH);

        if (!fgets(line, sizeof(line), stdin)) {
            continue;
        }

        line[strcspn(line, "\r\n")] = '\0';
        if (game_validate_sequence(line)) {
            strncpy(out_seq, line, SEQUENCE_LEN);
            out_seq[SEQUENCE_LEN] ='\0';
            break;
        }

        printf("Invalid sequence. Must be exactly 5 digits (0-9).\n");
    }
}

// Helper function: feedback prompt with fair play auto-computation check
static void get_valid_feedback(const char *secret, const char *guess, char *out_fb) {
    char expected[SEQUENCE_LEN + 1];
    game_compute_feedback(secret, guess, expected);

    char line[128];
    while (1) {
        printf("Enter 5-character feedback (x, o, -) [Suggested: %s]: ", expected);
        fflush(stdout);
        tcflush(STDIN_FILENO, TCIFLUSH);

        if (!fgets(line, sizeof(line), stdin)) {
            continue;
        }

        line[strcspn(line, "\r\n")] = '\0';

        // Pressing Enter directly accepts the computed feedback
        if (strlen(line) == 0) {
            strncpy(out_fb, expected, SEQUENCE_LEN);
            out_fb[SEQUENCE_LEN] = '\0';
            break;
        }

        if (!game_validate_feedback(line)) {
            printf("Invalid feedback. Must be exactly 5 characters of 'x', 'o', or '-'.\n");
            continue;
        }

        // Enforce fair play matching computed peg counts
        int expected_x = 0, expected_o = 0, expected_dash = 0;
        int actual_x = 0, actual_o = 0, actual_dash = 0;
        for (int i = 0; i < SEQUENCE_LEN; i++) {
            if (expected[i] == 'x') {
                expected_x++;
            }
            else if (expected[i] == 'o') {
                expected_o++;
            }
            else if (expected[i] == '-') {
                expected_dash++;
            }

            if (line[i] == 'x') {
                actual_x++;
            }
            else if (line[i] == 'o') {
                actual_o++;
            }
            else if (line[i] == '-') {
                actual_dash++;
            }
        }

        if (expected_x != actual_x || expected_o != actual_o || expected_dash != actual_dash) {
            printf("Feedback does not match the actual peg counts for this guess! Play fair.\n");
            continue;
        }

        strncpy(out_fb, line, SEQUENCE_LEN);
        out_fb[SEQUENCE_LEN] = '\0';
        break;
    }
}

// Helper function: waits for Enter to be pressed
static void wait_for_enter(const char *prompt) {
    printf("%s", prompt);
    fflush(stdout);
    char buffer[64];
    while (fgets(buffer, sizeof(buffer), stdin)) {
        if (strchr(buffer, '\n')) {
            break;
        }
    }
}

game_result_t play_as_mastermind(int game_sock, const char *peer_name) {
    char secret[SEQUENCE_LEN + 1];
    get_valid_sequence("Set your 5-digit secret sequence: ", secret);

    struct game_board board;
    game_init(&board, true, secret);
    game_render_board(&board);

    bool game_won = false;

    while (board.round_count < MAX_ROUNDS) {
        printf("\nWaiting for %s to make a guess...\n", peer_name);
        fflush(stdout);

        char guess_buffer[32];
        ssize_t n = recv_line(game_sock, guess_buffer, sizeof(guess_buffer));
        if (n <= 0) {
            char dc_msg[128];
            snprintf(dc_msg, sizeof(dc_msg), "\n%s disconnected. Press enter to go home.\n", peer_name);
            wait_for_enter(dc_msg);
            return GAME_RESULT_DISCONNECT;
        }

        if (!game_validate_sequence(guess_buffer)) {
            return GAME_RESULT_ERROR;
        }

        // Store incoming guess and display placeholder feedback so mastermind sees the guess
        strncpy(board.rounds[board.round_count].guess, guess_buffer, SEQUENCE_LEN);
        board.rounds[board.round_count].guess[SEQUENCE_LEN] = '\0';
        snprintf(board.rounds[board.round_count].feedback, sizeof(board.rounds[board.round_count].feedback), "-----");
        board.round_count++;
        game_render_board(&board);

        // Prompt mastermind for feedback
        char fb[SEQUENCE_LEN + 1];
        get_valid_feedback(secret, guess_buffer, fb);
        strncpy(board.rounds[board.round_count].feedback, fb, SEQUENCE_LEN);
        board.rounds[board.round_count].feedback[SEQUENCE_LEN] = '\0';

        // Send feedback to codebreaker
        char out_msg[16];
        snprintf(out_msg, sizeof(out_msg), "%s\n", fb);
        if (!send_all(game_sock, out_msg, strlen(out_msg))) {
            char dc_msg[128];
            snprintf(dc_msg, sizeof(dc_msg), "\n%s disconnected. Press enter to go home.\n", peer_name);
            wait_for_enter(dc_msg);
            return GAME_RESULT_DISCONNECT;
        }

        // Re-render board with the finalised pegs
        game_render_board(&board);

        if (game_is_winning_feedback(fb)) {
            game_won = true;
            break;
        }
    }

    // Ending transmission: transmit the master sequence to codebreaker
    char end_msg[32];
    snprintf(end_msg, sizeof(end_msg), "%s\n", secret);
    send_all (game_sock, end_msg, strlen(end_msg));
    shutdown(game_sock, SHUT_WR);

    if (game_won) {
        printf("\nGame Over: %s cracked the code in %d attempts!\n", peer_name, board.round_count);
    }
    else {
        printf("\nGame Over: %s exhausted all 12 attempts!\n", peer_name);
    }

    wait_for_enter("Press enter to go home.\n");
    return game_won ? GAME_RESULT_VICTORY : GAME_RESULT_DEFEAT;
}

game_result_t play_as_codebreaker(int game_sock, const char *peer_name) {
    struct game_board board;
    game_init(&board, false, NULL);
    game_render_board(&board);

    bool game_won = false;

    while (board.round_count < MAX_ROUNDS) {
        char guess[SEQUENCE_LEN + 1];
        char prompt[64];
        snprintf(prompt, sizeof(prompt), "\n[Round %d/%d] Enter your 5-digit guess: ", board.round_count + 1, MAX_ROUNDS);
        get_valid_sequence(prompt, guess);

        char send_buffer[16];
        snprintf(send_buffer, sizeof(send_buffer), "%s\n", guess);
        if (!send_all(game_sock, send_buffer, strlen(send_buffer))) {
            char dc_msg[128];
            snprintf(dc_msg, sizeof(dc_msg), "\n%s disconnected. Press enter to go home.\n", peer_name);
            wait_for_enter(dc_msg);
            return GAME_RESULT_DISCONNECT;
        }

        printf("Waiting for feedback from %s...\n", peer_name);
        fflush(stdout);

        char fb_buffer[32];
        ssize_t n = recv_line(game_sock, fb_buffer, sizeof(fb_buffer));

        if (n <= 0) {
            char dc_msg[128];
            snprintf(dc_msg, sizeof(dc_msg), "\n%s disconnected. Press enter to go home.\n", peer_name);
            wait_for_enter(dc_msg);
            return GAME_RESULT_DISCONNECT;
        }

        if (!game_validate_feedback(fb_buffer)) {
            return GAME_RESULT_ERROR;
        }

        strncpy(board.rounds[board.round_count].guess, guess, SEQUENCE_LEN);
        board.rounds[board.round_count].guess[SEQUENCE_LEN] = '\0';
        strncpy(board.rounds[board.round_count].feedback, fb_buffer, SEQUENCE_LEN);
        board.rounds[board.round_count].feedback[SEQUENCE_LEN] = '\0';
        board.round_count++;

        game_render_board(&board);

        if (game_is_winning_feedback(fb_buffer)) {
            game_won = true;
            break;
        }
    }

    // Receive the revealed secret code from mastermind
    char revealed_secret[32];
    ssize_t n = recv_line(game_sock, revealed_secret, sizeof(revealed_secret));
    if (n > 0 && strlen(revealed_secret) == SEQUENCE_LEN) {
        strncpy(board.secret, revealed_secret, SEQUENCE_LEN);
        board.secret[SEQUENCE_LEN] = '\0';
        game_render_board(&board);
    }

    if (game_won) {
        printf("\nCongratulations! You cracked the code in %d attempts!\n", board.round_count);
    }
    else {
        printf("\nGame Over! You exhausted all 12 attempts.\n");
    }

    wait_for_enter("Press enter to go home.\n");
    return game_won ? GAME_RESULT_VICTORY : GAME_RESULT_DEFEAT;
}
