//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/statement.h>

#include <string.h>

#include <internal/global/global.h>
#include <internal/cg/cg.h>
#include <internal/cg/codegen.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>

void var_declaration(void) {
    ast_node *left, *right, *tree;
    int id;

    match(T_INT, "i32");
    match_ident();

    char *varname = strdup(Text);

    addglob(varname);
    id = findglob(varname);
    genglobsym(varname);

    if (Token.token == T_ASSIGN) {
        match(T_ASSIGN, "=");

        right = make_leaf(A_LVIDENT, id);
        left = binexpr(0);
        tree = make_node(A_ASSIGN, left, NULL, right, 0);

        genAST(tree, -1, 0);
        genfreeregs();
    }

    match_semi();
}
