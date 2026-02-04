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
#include <sym/sym.h>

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
    n->v.intvalue = value;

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
    int id;

    switch (Token.token) {
        case T_INTLIT:
            n = make_leaf(A_INTLIT, Token.value);
            scan(&Token);
            return n;
        case T_IDENT:
            id = findglob(Text);
            if (id == -1)
            fprintf(stderr, "unknown variable %s\n", Text);
            n = make_leaf(A_IDENT, id);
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

    if (n->op == A_INTLIT)
        printf("int %d\n", n->v.intvalue);
    else
        printf("%d %s %d\n", leftval, ASTop[n->op], rightval);

    switch (n->op) {
        case A_ADD:
            return (leftval + rightval);
        case A_SUBTRACT:
            return (leftval - rightval);
        case A_MULTIPLY:
            return (leftval * rightval);
        case A_DIVIDE:
            return (leftval / rightval);
        case A_INTLIT:
            return (n->v.intvalue);
        default:
            fprintf(stderr, "unknown operator %d\n", n->op);
            exit(1);
    }
}

int genAST(struct ast_node *n, int reg) {
    int leftreg, rightreg;

    if (n->left)
        leftreg = genAST(n->left, -1);
    if (n->right)
        rightreg = genAST(n->right, leftreg);

    switch (n->op) {
        case A_ADD:
            return cgadd(leftreg, rightreg);
        case A_SUBTRACT:
            return cgsub(leftreg, rightreg);
        case A_MULTIPLY:
            return cgmul(leftreg, rightreg);
        case A_DIVIDE:
            return cgdiv(leftreg, rightreg);
        case A_INTLIT:
            return (cgloadint(n->v.intvalue));
        case A_IDENT:
            return (cgloadglob(Gsym[n->v.id].name));
        case A_LVIDENT:
            return (cgstorglob(reg, Gsym[n->v.id].name));
        case A_ASSIGN:
            return (rightreg);
        case A_EQ:
            return (cgequal(leftreg, rightreg));
        case A_NE:
            return (cgnotequal(leftreg, rightreg));
        case A_LT:
            return (cglessthan(leftreg, rightreg));
        case A_GT:
            return (cggreaterthan(leftreg, rightreg));
        case A_LE:
            return (cglessequal(leftreg, rightreg));
        case A_GE:
            return (cggreaterequal(leftreg, rightreg));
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
