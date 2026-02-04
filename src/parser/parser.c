//
// Created by s chernyavskiy on 03.02.2026.
//

#include <internal/parser/parser.h>

#include <stdlib.h>

#include <internal/ast/node.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>

int arithop(int token) {
    if (token > T_EOF && token < T_INTLIT)
        return (token);

    fprintf(stderr, "unknown token in arithop() on line %d\n", Line);
    exit(1);
}

ast_node *primary(void) {
    ast_node *n;
    int id;

    switch (Token.token) {
        case T_INTLIT:
            n = make_leaf(A_INTLIT, Token.value);
            scan(&Token);
            return n;
        case T_IDENT:
            id = findglob(Text);
            if (id == -1)
                fprintf(stderr, "unknown variable %s\n", Text);
            n = make_leaf(A_IDENT, id);
            scan(&Token);
            return n;
        case T_LPAREN:
            match(T_LPAREN, "(");
            n = binexpr(0);
            match(T_RPAREN, ")");
            return n;
        default:
            fprintf(stderr, "syntax error on line %d\n", Line);
            exit(1);
    }
}

// TODO: Think of a better name and better way to distinguish precedences.
static int opprec[] = {
    0, 1, 1,                  // T_EOF, T_PLUS, T_MINUS
    2, 2,                     // T_STAR, T_SLASH
    3, 3,                     // T_EQ, T_NE
    4, 4, 4, 4                // T_LT, T_GT, T_LE, T_GE
};

// TODO: Check if i actually need this function elsewhere, or this could be made static.
static int op_precedence(int token) {
    int prec = opprec[token];
    if (prec == 0) {
        fprintf(stderr, "syntax error on line %d, token %d\n", Line, token);
        exit(1);
    }

    return prec;
}

// TODO: Document the behaviour and especially what `prevtokprec` means (previous token precedence)
ast_node *binexpr(int prevtokprec) {
    ast_node *left, *right;
    int token;

    left = primary();

    token = Token.token;
    if (token == T_SEMI || token == T_RPAREN || token == T_EOF)
        return left;

    while (op_precedence(token) > prevtokprec) {
        scan(&Token);
        right = binexpr(op_precedence(token));
        left = make_node(arithop(token), left, right, 0);

        token = Token.token;
        if (token == T_SEMI || token == T_RPAREN || token == T_EOF)
            return left;
    }

    return left;
}
