#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils.h"
#include "parse.h"
#include "log.h"

// reading the first number
uint64_t parseUptime(size_t size, char *buffer) {
    size_t i = 0;

    // should be maximum 16 characters
    size_t number_size = 16;
    char number[number_size];
    memset(number, 0, sizeof(number));
    while(i < size && i < number_size) {
        char c = buffer[i];
        if(c == '\0') {
            break;
        }
        if(c == ' ') {
            break;
        }

        number[i] = c;
        i++;
    }

    uint64_t n = strtoull(number, NULL, 10);
    return n;
}
