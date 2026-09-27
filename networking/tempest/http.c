#include "http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *url_encode_spaces(const char *city_name) {
    if (!city_name) {
        return NULL;
    }

    size_t space_count = 0;
    size_t len = strlen(city_name);

    for (size_t i = 0; i < len; i++) {
        if (city_name[i] == ' ') {
            space_count++;
        }
    }

    // Every space adds 2 extra bytes (' ' -> '%20'), plus 1 byte for '\0
    size_t encoded_len = len + (space_count *2) + 1;
    char *encoded = malloc(encoded_len);
    if (!encoded) {
        return NULL;
    }

    size_t idx = 0;
    for (size_t i = 0; i < len; i++) {
        if (city_name[i] == ' ') {
            encoded[idx++] = '%';
            encoded[idx++] = '2';
            encoded[idx++] = '0';
        }
        else {
            encoded[idx++] = city_name[i];
        }
    }

    encoded[idx] = '\0';

    return encoded;
}

char *build_http_request(const char *host, const char *city_name) {
    char *encoded_city = url_encode_spaces(city_name);
    if (!encoded_city) {
        return NULL;
    }

    // Query snprintf with NULL/0 to calculate the buffer required
    int needed = snprintf(NULL, 0, "GET /%s?0T HTTP/1.1\r\nHost: %s\r\nUser-Agent: curl/7.68.0\r\nConnection: close\r\n\r\n", encoded_city, host);

    if (needed < 0) {
        free(encoded_city);
        return NULL;
    }

    char *request = malloc(needed + 1);
    if (!request) {
        free(encoded_city);
        return NULL;
    }

    // Allocate the calculated buffer size for request and place the entire HTTP request in it
    snprintf(request, needed + 1, "GET /%s?0T HTTP/1.1\r\nHost: %s\r\nUser-Agent: curl/7.68.0\r\nConnection: close\r\n\r\n", encoded_city, host);
    
    // Free the intermediate encoded city name
    free(encoded_city);
    return request;
}