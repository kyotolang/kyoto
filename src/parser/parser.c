//
// Created by s chernyavskiy on 03.02.2026.
//

#include <parser/parser.h>

#include <stdlib.h>

#include <ast/ast.h>
#include <global/global.h>
#include <scanner/scanner.h>
#include <scanner/token.h>

int arithop(int token) {
    switch (token) {
        case T_PLUS:
            return A_ADD;
        case T_MINUS:
            return A_SUB;
        case T_DIV:
            return A_DIV;
        case T_MUL:
            return A_MUL;
        default:
            fprintf(stderr, "unknown token in arithop() on line %d\n", Line);
            exit(1);
    }
}
