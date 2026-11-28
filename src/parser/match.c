//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/match.h>

#include <internal/global/global.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

void match(int t, char *what)
{
    // TODO: Refactor interaction with Token.token with getter function
    if (Token.token == t)
    {
        scan(&Token);
    }
    else
    {
        fatalf("%s expected on line %d\n", what, Line);
    }
}

void match_semi(void) { match(T_SEMI, ";"); }

void match_ident(void) { match(T_IDENT, "identifier"); }

void match_lbrace(void)
{
    match(T_LBRACE, "{");
}

void match_rbrace(void)
{
    match(T_RBRACE, "}");
}

void match_lparen(void)
{
    match(T_LPAREN, "(");
}

void match_rparen(void)
{
    match(T_RPAREN, ")");
}
