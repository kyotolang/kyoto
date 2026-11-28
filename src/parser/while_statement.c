//
// Created by chernyavskiy on 2/6/26.
//

#include <internal/parser/statement.h>
#include <internal/global/global.h>

#include <stddef.h>

#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

ast_node *while_statement(void)
{
    ast_node *condition, *body;

    match(T_WHILE, "while");
    match_lparen();

    condition = binexpr(0);
    match_rparen();

    LoopDepth++;
    body = compound_statement();
    LoopDepth--;

    return make_node(A_WHILE, condition, NULL, body, 0);
}
