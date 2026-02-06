//
// Created by chernyavskiy on 2/6/26.
//

#include <internal/parser/statement.h>

#include <stddef.h>

#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

ast_node *while_statement(void) {
    ast_node *condition, *body;

    match(T_WHILE, "while");
    match_lparen();

    condition = binexpr(0);
    if (condition->op < A_EQ || condition->op > A_GE) {
        fatalf("bad comparison operator: %d", condition->op);
    }

    match_rparen();

    body = compound_statement();

    return make_node(A_WHILE, condition, NULL, body, 0);
}
