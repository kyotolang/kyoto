//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/match.h>

#include <stdlib.h>

#include <internal/global/global.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>

void match(int t, char *what) {
    // TODO: Refactor interaction with Token.token with some tmpee
    if (Token.token == t) {
        scan(&Token);
    } else {
        printf("%s expected on line %d\n", what, Line);
        exit(1);
    }
}

void match_semi(void) { match(T_SEMI, ";"); }

void match_ident(void) { match(T_IDENT, "identifier"); }
