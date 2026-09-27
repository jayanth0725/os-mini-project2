#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "client.h"

int main(int argc, char *argv[]){
    // Check for correct argument count
    if (argc < 2 || strlen(argv[1]) == 0) {
        fprintf(stderr, "tempest: invalid location\n");
        exit(EXIT_FAILURE);
    }
    
    if (argc > 3 || (argc == 3 && strcmp(argv[2], "--raw") != 0)) {
        fprintf(stderr, "tempest: too many arguments\n");
        exit(EXIT_FAILURE);
    }

    int sockfd;
    struct addrinfo *result = NULL;

    // Resolve wttr.is
    if (resolve_host("wttr.is", "http", &result) != 0) {
        exit(EXIT_FAILURE);
    }

    sockfd = connect_to_host(result);

    freeaddrinfo(result); // Finished with this structure

    if (sockfd < 0) {
        exit(EXIT_FAILURE);
    }

    close(sockfd);
    
    return 0;
}