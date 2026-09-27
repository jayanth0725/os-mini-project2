#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>

// Helper function to handle cities with multiple words via url encoding
char *url_encode_spaces(const char *city_name);

// Builds the http request to send to the host (wttr.is)
char *build_http_request(const char *host, const char *city_name);

#endif