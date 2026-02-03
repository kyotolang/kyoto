//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_AST_H
#define KERN_AST_H

enum {
    A_ADD, A_SUB, A_MUL, A_DIV, A_INT, A_ASSIGN, A_LVIDENT, A_IDENT, A_INTLIT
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