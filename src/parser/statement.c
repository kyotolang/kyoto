#include <internal/parser/statement.h>

#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

ast_node *single_statement(void) {
    switch (Token.token) {
        case T_PRINT:
            return print_statement();
        case T_I32:
            var_declaration();
            return NULL;
        case T_IDENT:
            return assignment_statement();
        case T_IF:
            return if_statement();
        case T_WHILE:
            return while_statement();
        case T_FOR:
            return for_statement();
        default:
            fatalf("syntax error, token %d on line %d\n", Token.token, Line);
    }
}

ast_node *compound_statement(void) {
    ast_node *left = NULL;
    ast_node *tree;

    match_lbrace();

    while (Token.token != T_RBRACE) {
        tree = single_statement();

        if (tree != NULL) {
            if (left == NULL)
                left = tree;
            else
                left = make_node(A_GLUE, left, NULL, tree, 0);
        }
    }
    match_rbrace();
    return left;
}
