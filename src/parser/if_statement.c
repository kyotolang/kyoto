//
// Created by chernyavskiy on 2/6/26.
//

#include <internal/parser/statement.h>

#include <internal/global/global.h>

#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

ast_node *if_statement(void) {
    ast_node *condition_ast, *true_ast, *false_ast = NULL;

    match(T_IF, "if");
    match_lparen();

    condition_ast = binexpr(0);

    if (condition_ast->op < A_EQ || condition_ast->op > A_GE) {
        fatalf("bad comparison op %d", condition_ast->op);
    }

    match_rparen();

    true_ast = compound_statement();

    if (Token.token == T_ELSE) {
        scan(&Token);
        false_ast = compound_statement();
    }

    return make_node(A_IF, condition_ast, true_ast, false_ast, 0);
}
