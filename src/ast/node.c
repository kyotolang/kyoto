//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/ast/node.h>

#include <stdio.h>
#include <stdlib.h>

ast_node *make_node(int op, ast_node *left, ast_node *right, int value) {
    ast_node *n = malloc(sizeof(ast_node));
    if (n == NULL) {
        fprintf(stderr, "unable to malloc in make_node\n");
        exit(1);
    }

    n->op = op;
    n->left = left;
    n->right = right;
    n->v.intvalue = value;

    return n;
}

ast_node *make_leaf(int op, int value) {
    return make_node(op, NULL, NULL, value);
}

ast_node *make_unary(int op, ast_node *left, int value) {
    return make_node(op, left, NULL, value);
}
