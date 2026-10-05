#ifndef SESSION_H
#define SESSION_H

// Status codes returned by gameplay functions
typedef enum {
    GAME_RESULT_VICTORY,        // Codebreaker found the sequence
    GAME_RESULT_DEFEAT,         // 12 rounds exhausted without discovering sequence
    GAME_RESULT_DISCONNECT,     // Peer disconnected / socket closed unexpectedly 
    GAME_RESULT_ERROR           // Fatal system or socket error   
} game_result_t;

// Mastermind: sets secret code, receives quesses, returns feedback, reveals secret upon finish
game_result_t play_as_mastermind(int game_sock, const char *peer_name);

// Codebreaker: display blank board, inputs guesses, receives feedback, reveals secret upon finish
game_result_t play_as_codebreaker(int game_sock, const char *peer_name);

#endif