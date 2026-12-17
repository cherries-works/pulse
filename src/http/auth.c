#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>

#include "http.h"
#include "config.h"

static int base64Value(char c) {
    if(c >= 'A' && c <= 'Z') return c - 'A';
    if(c >= 'a' && c <= 'z') return c - 'a' + 26;
    if(c >= '0' && c <= '9') return c - '0' + 52;
    if(c == '+') return 62;
    if(c == '/') return 63;
    return -1;
}

bool requestAuthorized(char *request, CWConfig config) {
    char *header = strstr(request, "Authorization: Basic ");
    if(header == NULL) return false;

    char *start = header + strlen("Authorization: Basic ");
    char *end = strpbrk(start, "\r\n");
    if(end == NULL) return false;

    char encoded[512];
    size_t len = (size_t)(end - start);
    if(len == 0 || len >= sizeof(encoded)) return false;
    memcpy(encoded, start, len);
    encoded[len] = '\0';

    char decoded[256];
    size_t decoded_len = 0;

    int bit_buffer = 0;
    int bits = 0;
    for(size_t i = 0; encoded[i] != '\0'; i++) {
        if(encoded[i] == '=') break;

        int value = base64Value(encoded[i]);
        if(value < 0) return false;

        bit_buffer = (bit_buffer << 6) | value;
        bits += 6;

        if(bits >= 8) {
            bits -= 8;

            if(decoded_len >= sizeof(decoded) - 1) return false;
            decoded[decoded_len++] = (char)((bit_buffer >> bits) & 0xFF);
        }
    }
    decoded[decoded_len] = '\0';

    char *colon = strchr(decoded, ':');
    if(colon == NULL) return false;
    *colon = '\0';

    if(strcmp(decoded, config.api_username) != 0) return false;
    if(strcmp(colon + 1, config.api_password) != 0) return false;

    return true;
}

void routeUnauthorized(
    int new_socket,
    char *response,
    size_t response_size
) {
    snprintf(
        response,
        response_size,
        "HTTP/1.1 401 Unauthorized\r\n"
        "WWW-Authenticate: Basic realm=\"pulse\"\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\": \"Unauthorized\","
        "\"success\":false,"
        "\"timestamp\":%ld"
        "}",
        time(NULL)
    );

    ssize_t result = write(new_socket, response, strlen(response));
    if(result <= 0) return;
}
