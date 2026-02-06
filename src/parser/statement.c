#include <internal/parser/statement.h>

#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

ast_node *compound_statement(void) {
    ast_node *left = NULL;
    ast_node *tree;

    match_lbrace();

    while (1) {
        switch (Token.token) {
            case T_PRINT:
                tree = print_statement();
                break;
            case T_INT:
                var_declaration();
                tree = NULL;
                break;
            case T_IDENT:
                tree = assignment_statement();
                break;
            case T_IF:
                tree = if_statement();
                break;
            case T_WHILE:
                tree = while_statement();
                break;
            case T_RBRACE:
                match_rbrace();
                return left;
            case T_LBRACE:
                tree = compound_statement();
                break;
            case T_FOR:
                tree = for_statement();
                break;
            default:
                fatalf("syntax error, token %d on line %d\n", Token.token, Line);
        }


        if (tree) {
            if (left == NULL) {
                left = tree;
            } else {
                left = make_node(A_GLUE, left, NULL, tree, 0);
            }
        }
    }
}
