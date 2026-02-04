//
// Created by s chernyavskiy on 03.02.2026.
//

#include <stdio.h>
#include <stdlib.h>
#include <expr/expr.h>

#include "global/global.h"

// TODO: Think of a better name and better way to distinguish precedences.
static int opprec[] = {
    0, 1, 1,                  // T_EOF, T_PLUS, T_MINUS
    2, 2,                     // T_STAR, T_SLASH
    3, 3,                     // T_EQ, T_NE
    4, 4, 4, 4                // T_LT, T_GT, T_LE, T_GE
};

int op_precedence(int token) {
    int prec = opprec[token];
    if (prec == 0) {
        fprintf(stderr, "syntax error on line %d, token %d\n", Line, token);
        exit(1);
    }

    return prec;
}
