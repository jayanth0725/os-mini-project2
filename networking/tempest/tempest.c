#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <netdb.h>
#include "client.h"

int main(int argc, char *argv[]){
    // Check for correct argument count
    if (argc > 3 || (argc == 3 && strcmp(argv[2], "--raw") != 0)) {
        fprintf(stderr, "tempest: too many arguments\n");
        exit(EXIT_FAILURE);
    }

    if (argc < 2) {
        fprintf(stderr, "tempest: location is required\n");
        exit(EXIT_FAILURE);
    }
    
    struct addrinfo *result = NULL;

    // Resolve wttr.is
    if (resolve_host("wttr.is", "http", &result) != 0) {
        exit(EXIT_FAILURE);
    }

    // Clean up allocated address info
    if (result != NULL){
        freeaddrinfo(result);
    }
    
    return 0;
}