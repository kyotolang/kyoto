//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/util/util.h>

#include <stdio.h>

void fatal(const char *msg, const char* arg) {
    fprintf(stderr, "%s: %s\n", msg, arg);
}
