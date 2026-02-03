//
// Created by s chernyavskiy on 03.02.2026.
//

#include <ast/ast.h>

#include <stdio.h>
#include <stdlib.h>

#include <global/global.h>
#include <parser/parser.h>
#include <scanner/scanner.h>
#include <scanner/token.h>

struct ast_node *make_node(int op, struct ast_node *left, struct ast_node *right, int value) {
    struct ast_node *n = malloc(sizeof(struct ast_node));
    if (n == NULL) {
        fprintf(stderr, "unable to malloc in make_node\n");
        exit(1);
    }

    n->op = op;
    n->left = left;
    n->right = right;
    n->value = value;

    return n;
}

struct ast_node *make_leaf(int op, int value) {
    return make_node(op, NULL, NULL, value);
}

struct ast_node *make_unary(int op, struct ast_node *left, int value) {
    return make_node(op, left, NULL, value);
}

struct ast_node *primary(void) {
    struct ast_node *n;

    switch (Token.token) {
        case T_INT:
            n = make_leaf(A_INT, Token.value);
            scan(&Token);
            return n;
        default:
            fprintf(stderr, "syntax error on line %d\n", Line);
            exit(1);
    }
}

struct ast_node *binexpr(void) {
    struct ast_node *n, *left, *right;
    int nodetype;

    left = primary();

    if (Token.token == T_EOF)
        return (left);

    nodetype = arithop(Token.token);

    scan(&Token);

    right = binexpr();

    n = make_node(nodetype, left, right, 0);
    return (n);
}

static char *ASTop[] = {"+", "-", "*", "/"};

int interpretAST(struct ast_node *n) {
    int leftval, rightval;

    if (n->left)
        leftval = interpretAST(n->left);
    if (n->right)
        rightval = interpretAST(n->right);

    if (n->op == A_INT)
        printf("int %d\n", n->value);
    else
        printf("%d %s %d\n", leftval, ASTop[n->op], rightval);

    switch (n->op) {
        case A_ADD:
            return (leftval + rightval);
        case A_SUB:
            return (leftval - rightval);
        case A_MUL:
            return (leftval * rightval);
        case A_DIV:
            return (leftval / rightval);
        case A_INT:
            return (n->value);
        default:
            fprintf(stderr, "unknown operator %d\n", n->op);
            exit(1);
    }
}
