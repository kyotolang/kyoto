//
// Created by s chernyavskiy on 03.02.2026.
//

#include <stdio.h>
#include <stdlib.h>
#include <expr/expr.h>

#include "global/global.h"

// TODO: think of a better name and better way to distinguish precedences.
static int opprec[] = {
    0, // EOF
    1, // +
    1, // -
    2, // *
    2, // /
    0, // int
};

int op_precedence(int token) {
    int prec = opprec[token];
    if (prec == 0) {
        fprintf(stderr, "syntax error on line %d, token %d\n", Line, token);
        exit(1);
    }

    return prec;
}
