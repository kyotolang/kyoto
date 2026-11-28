//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/statement.h>

#include <internal/cg/codegen.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/token.h>

ast_node *print_statement(void)
{
    ast_node *tree;

    match(T_PRINT, "print");

    tree = binexpr(0);
    tree = make_unary(A_PRINT, tree, 0);

    match_semi();

    return tree;
}
