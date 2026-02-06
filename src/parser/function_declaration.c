//
// Created by chernyavskiy on 2/6/26.
//

#include <internal/parser/statement.h>

#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

int parse_type(void) {
    int type;

    switch (Token.token) {
        case T_VOID:
            type = TYPE_VOID;
            break;
        case T_I32:
            type = TYPE_I32;
            break;
        default:
            fatalf("expected type on line %d\n", Line);
    }

    scan(&Token);
    return type;
}

ast_node *function_declaration(void) {
    ast_node *tree;
    int name;
    int return_type = TYPE_VOID;

    match(T_FUNCTION, "function");
    match_ident();
    name = addglob(Text);

    match_lparen();
    match_rparen();

    if (Token.token == T_ARROW) {
        scan(&Token);
        return_type = parse_type();
    }

    tree = compound_statement();

    return make_function_node(tree, name, return_type);
}
