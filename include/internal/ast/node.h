//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

typedef enum ast_node_kind {
    A_ADD = 1, A_SUBTRACT, A_MULTIPLY, A_DIVIDE,
    A_EQ, A_NE, A_LT, A_LE, A_GT, A_GE,
    A_INTLIT,
    A_IDENT, A_LVIDENT, A_ASSIGN
} ast_node_kind;

typedef struct ast_node ast_node;

struct ast_node {
    ast_node_kind op;
    ast_node *left;
    ast_node *right;

    union {
        int intvalue;
        int id;
    } v;
};

ast_node *make_node(int op, ast_node *left, ast_node *right, int value);

ast_node *make_leaf(int op, int value);

ast_node *make_unary(int op, ast_node *left, int value);
