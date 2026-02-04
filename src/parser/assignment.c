//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/assignment.h>

#include <stdio.h>
#include <stdlib.h>

#include <internal/ast/node.h>
#include <internal/cg/codegen.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/sym/symbol.h>

void assignment_statement(void) {
    ast_node *left, *right, *tree;
    int id;

    match_ident();

    if ((id = findglob(Text)) == -1) {
        printf("undeclared variable %s", Text);
        exit(1);
    }

    right = make_leaf(A_LVIDENT, id);

    match(T_ASSIGN, "=");

    left = binexpr(0);

    tree = make_node(A_ASSIGN, left, right, 0);

    genAST(tree, -1);
    genfreeregs();

    match_semi();
}
