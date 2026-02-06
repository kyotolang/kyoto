//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/ast/node.h>

#include <stdio.h>
#include <stdlib.h>
#include <internal/util/util.h>

ast_node *make_node(int op, ast_node *left, ast_node *mid, ast_node *right, int value) {
    ast_node *n = malloc(sizeof(ast_node));
    if (n == NULL) {
        fatalf("unable to malloc in make_node\n");
    }

    n->op = op;
    n->left = left;
    n->mid = mid;
    n->right = right;
    n->v.intvalue = value;

    return n;
}

ast_node *make_leaf(int op, int value) {
    return make_node(op, NULL, NULL, NULL, value);
}

ast_node *make_unary(int op, ast_node *left, int value) {
    return make_node(op, left, NULL, NULL, value);
}

ast_node *make_function_node(ast_node *body, int name, int return_type) {
    ast_node *n = malloc(sizeof(*n));
    n->op = A_FUNCTION;
    n->left = body;
    n->v.id = name;
    n->type = return_type;
    return n;
}