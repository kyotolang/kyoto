//
// Created by chernyavskiy on 2/6/26.
//

#include <stdlib.h>
#include <internal/parser/statement.h>

#include <string.h>
#include <internal/cg/cg.h>

#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

ast_node *for_statement(void) {
    ast_node *start_ast, *end_ast, *step_ast = NULL;
    ast_node *init_ast, *condition_ast, *incr_ast, *body_ast;
    ast_node *tree;
    char *ident_name;
    int ident_id;

    match(T_FOR, "for");
    match_lparen();

    if (Token.token != T_I32) {
        fatalf("expected type declaration after 'for', got %s on line %d\n",
               Text, Line);
    }
    scan(&Token); // Skip type keyword

    if (Token.token != T_IDENT) {
        fatalf("expected identifier after type, got %s on line %d\n",
               Text, Line);
    }

    ident_name = strdup(Text);
    scan(&Token);

    ident_id = addglob(ident_name);

    genglobsym(ident_name); // TODO: Fix this workaround somehow.

    match(T_IN, "in");

    start_ast = binexpr(0);

    match(T_DOTDOT, "..");

    end_ast = binexpr(0);

    int descending = 0;

    if (start_ast->op == A_INTLIT && end_ast->op == A_INTLIT) {
        if (start_ast->v.intvalue > end_ast->v.intvalue)
            descending = 1;
    }

    if (Token.token == T_STEP) {
        // NOTE: step is optional
        scan(&Token);
        step_ast = binexpr(0);
    }

    match_rparen();

    body_ast = compound_statement();

    init_ast = make_node(A_ASSIGN,
                         make_leaf(A_LVIDENT, ident_id),
                         NULL, start_ast, 0);

    ast_node *step_value;

    if (step_ast)
        step_value = step_ast;
    else
        step_value = make_leaf(A_INTLIT, 1);

    if (!descending) {
        condition_ast = make_node(
            A_LE,
            make_leaf(A_IDENT, ident_id),
            NULL,
            end_ast,
            0
        );

        incr_ast = make_node(
            A_ASSIGN,
            make_leaf(A_LVIDENT, ident_id),
            NULL,
            make_node(
                A_ADD,
                make_leaf(A_IDENT, ident_id),
                NULL,
                step_value,
                0
            ),
            0
        );
    } else {
        condition_ast = make_node(
            A_GE,
            make_leaf(A_IDENT, ident_id),
            NULL,
            end_ast,
            0
        );

        incr_ast = make_node(
            A_ASSIGN,
            make_leaf(A_LVIDENT, ident_id),
            NULL,
            make_node(
                A_SUBTRACT,
                make_leaf(A_IDENT, ident_id),
                NULL,
                step_value,
                0
            ),
            0
        );
    }

    ast_node *while_body = make_node(A_GLUE, body_ast, NULL, incr_ast, 0);
    ast_node *while_ast = make_node(A_WHILE, condition_ast, NULL, while_body, 0);

    tree = make_node(A_GLUE, init_ast, NULL, while_ast, 0);

    return tree;
}
