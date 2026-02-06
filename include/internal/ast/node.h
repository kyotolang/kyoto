//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

#define NOREG (-1)

typedef enum ast_node_kind {
    A_ADD = 1, A_SUBTRACT, A_MULTIPLY, A_DIVIDE,
    A_EQ, A_NE, A_LT, A_LE, A_GT, A_GE,
    A_INTLIT,
    A_IDENT, A_LVIDENT, A_ASSIGN,
    A_GLUE, A_IF, A_WHILE,
    A_PRINT,
    A_FUNCTION,
} ast_node_kind;

typedef struct ast_node ast_node;

struct ast_node {
    ast_node_kind op;
    ast_node *left;
    ast_node *mid; // TODO: this was added as a workaround for `if` statements. Might fix this in future thoguh
    ast_node *right;

    union {
        int intvalue;
        int id;
    } v;

    int type;
};

ast_node *make_node(int op, ast_node *left, ast_node *mid, ast_node *right, int value);

ast_node *make_leaf(int op, int value);

ast_node *make_unary(int op, ast_node *left, int value);

ast_node *make_function_node(ast_node *body, int name, int return_type);
