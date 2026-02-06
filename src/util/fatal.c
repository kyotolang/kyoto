//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/util/util.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void fatalf(const char *msg, ...) {
    va_list args;
    va_start(args, msg);

    vfprintf(stderr, msg, args);

    va_end(args);
    exit(1);
}
