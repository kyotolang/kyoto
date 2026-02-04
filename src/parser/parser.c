//
// Created by s chernyavskiy on 03.02.2026.
//

#include <parser/parser.h>

#include <stdlib.h>

#include <global/global.h>
#include <scanner/scanner.h>
#include <scanner/token.h>

int arithop(int token) {
    if (token > T_EOF && token < T_INTLIT)
        return (token);

    fprintf(stderr, "unknown token in arithop() on line %d\n", Line);
    exit(1);
}
