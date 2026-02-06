//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/statement.h>

#include <internal/ast/node.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

ast_node *assignment_statement(void) {
    ast_node *left, *right, *tree;
    int id;

    match_ident();

    if ((id = findglob(Text)) == -1) {
        fatalf("undeclared variable %s\n", Text);
    }

    right = make_leaf(A_LVIDENT, id);

    match(T_ASSIGN, "=");

    left = binexpr(0);

    tree = make_node(A_ASSIGN, left, NULL, right, 0);

    match_semi();

    return tree;
}
