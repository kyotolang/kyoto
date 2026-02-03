//
// Created by s chernyavskiy on 03.02.2026.
//

#include <ast/ast.h>

#include <stdio.h>
#include <stdlib.h>

#include <ast/ast.h>
#include <cg/cg.h>
#include <expr/expr.h>
#include <global/global.h>
#include <parser/parser.h>
#include <scanner/scanner.h>
#include <scanner/token.h>

extern void match(int t, char *what);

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
        case T_LPAREN:
            match(T_LPAREN, "(");
            n = binexpr(0);
            match(T_RPAREN, ")");
            return n;
        default:
            fprintf(stderr, "syntax error on line %d\n", Line);
            exit(1);
    }
}

struct ast_node *binexpr(int prevtokprec) {
    struct ast_node *left, *right;
    int token;

    left = primary();

    token = Token.token;
    if (token == T_SEMI || token == T_RPAREN || token == T_EOF)
        return (left);

    while (op_precedence(token) > prevtokprec) {
        scan(&Token);
        right = binexpr(op_precedence(token));
        left = make_node(arithop(token), left, right, 0);

        token = Token.token;
        if (token == T_SEMI || token == T_RPAREN || token == T_EOF)
            return (left);
    }

    return (left);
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

int genAST(struct ast_node *n) {
    int leftreg, rightreg;

    if (n->left)
        leftreg = genAST(n->left);
    if (n->right)
        rightreg = genAST(n->right);

    switch (n->op) {
        case A_ADD:
            return cgadd(leftreg, rightreg);
        case A_SUB:
            return cgsub(leftreg, rightreg);
        case A_MUL:
            return cgmul(leftreg, rightreg);
        case A_DIV:
            return cgdiv(leftreg, rightreg);
        case A_INT:
            return cgload(n->value);
        default:
            fprintf(stderr, "unknown operator %d\n", n->op);
            exit(1);
    }
}

void genpreamble() {
    cgpreamble();
}
void genpostamble() {
    cgpostamble();
}
void genfreeregs() {
    freeall_registers();
}
void genprintint(int reg) {
    cgprintint(reg);
}

void generatecode(struct ast_node *root) {
    int reg;

    cgpreamble();
    reg = genAST(root);
    cgprintint(reg);
    cgpostamble();
}
