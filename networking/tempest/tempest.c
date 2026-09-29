#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include "client.h"
#include "http.h"

#define TIMEOUT_SECONDS 10

int main(int argc, char *argv[]){
    // Check for correct argument count
    if (argc < 2 || strlen(argv[1]) == 0) {
        fprintf(stderr, "tempest: invalid location\n");
        exit(EXIT_FAILURE);
    }

    bool raw_flag = false;
    if(argc == 3) {
        if (strcmp(argv[2], "--raw") == 0) {
            raw_flag = true;
        }
        else {
            fprintf(stderr, "tempest: too many arguments\n");
            exit(EXIT_FAILURE);
        }
    }
    else if (argc > 3) {
        fprintf(stderr, "tempest: too many arguments\n");
        exit(EXIT_FAILURE);
    }

    // Set timeout for the entire request lifecycle
    struct timespec timeout;
    clock_gettime(CLOCK_MONOTONIC, &timeout);
    timeout.tv_sec += TIMEOUT_SECONDS;

    struct addrinfo *result = NULL;

    // Resolve wttr.is
    if (resolve_host("wttr.is", "http", &result) != 0) {
        exit(EXIT_FAILURE);
    }

    int sockfd = connect_to_host(result, &timeout);
    freeaddrinfo(result); // Finished with this structure

    if (sockfd < 0) {
        exit(EXIT_FAILURE);
    }

    char *request = build_http_request("wttr.is", argv[1]);
    if (!request) {
        close(sockfd);
        return EXIT_FAILURE;
    }

    if (sendall(sockfd, request, strlen(request), &timeout) != 0) {
        free(request);
        close(sockfd);
        return EXIT_FAILURE;
    }

    char *response = recv_response(sockfd, &timeout);
    close(sockfd);

    if (!response) {
        free(request);
        exit(EXIT_FAILURE);
    }

    int status = parse_and_print_response(request, response, raw_flag);

    free(request);
    free(response);
    
    return (status == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}