//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_AST_H
#define KERN_AST_H

// TODO: Document on how types are arranged based on their precedence.
enum {
    A_ADD=1, A_SUBTRACT, A_MULTIPLY, A_DIVIDE,
    A_EQ, A_NE, A_LT, A_LE, A_GT, A_GE,
    A_INTLIT,
    A_IDENT, A_LVIDENT, A_ASSIGN
};

struct ast_node {
    int op;
    struct ast_node *left;
    struct ast_node *right;
    union {
        int intvalue;
        int id;
    } v;
};

struct ast_node *make_node(int op, struct ast_node *left, struct ast_node *right, int value);

struct ast_node *make_leaf(int op, int value);

struct ast_node *make_unary(int op, struct ast_node *left, int value);

struct ast_node *primary(void);

// TODO: Document the behaviour and especcialy what `prevtokprec` means (previous token precedence)
struct ast_node *binexpr(int prevtokprec);

int interpretAST(struct ast_node *n);

int genAST(struct ast_node *n, int reg);

void genpreamble();

void genpostamble();

void genfreeregs();

void genprintint(int reg);

#endif //KERN_AST_H