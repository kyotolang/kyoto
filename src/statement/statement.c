#include <statement/statement.h>

#include <stdlib.h>
#include <string.h>

#include <ast/ast.h>
#include <cg/cg.h>
#include <global/global.h>
#include <scanner/scanner.h>
#include <scanner/token.h>
#include <sym/sym.h>

void match(int t, char *what) {
    if (Token.token == t) {
        scan(&Token);
    } else {
        printf("%s expected on line %d\n", what, Line);
        exit(1);
    }
}

void statements(void) {
    while (1) {
        switch (Token.token) {
            case T_PRINT:
                print_statement();
                break;
            case T_INT:
                var_declaration();
                break;
            case T_IDENT:
                assignment_statement();
                break;
            case T_EOF:
                return;
            default:
                printf("syntax error, token %d on line %d\n", Token.token, Line);
                exit(1);
        }
    }
}

void var_declaration(void) {
    struct ast_node *left, *right, *tree;
    int id;

    match(T_INT, "i32");
    ident();

    char *varname = strdup(Text);

    addglob(varname);
    id = findglob(varname);
    genglobsym(varname);

    if (Token.token == T_ASSIGN) {
        match(T_ASSIGN, "=");

        right = make_leaf(A_LVIDENT, id);
        left = binexpr(0);
        tree = make_node(A_ASSIGN, left, right, 0);

        genAST(tree, -1);
        genfreeregs();
    }

    semi();
}

void print_statement(void) {
    struct ast_node *tree;
    int reg;

    match(T_PRINT, "print");

    tree = binexpr(0);
    reg = genAST(tree, -1);
    genprintint(reg);
    genfreeregs();

    semi();
}

void assignment_statement(void) {
    struct ast_node *left, *right, *tree;
    int id;

    ident();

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

    semi();
}

void semi(void) { match(T_SEMI, ";"); }

void ident(void) { match(T_IDENT, "identifier"); }
