//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/cg/codegen.h>

#include <internal/cg/cg.h>
#include <internal/global/global.h>
#include <internal/util/util.h>

static int label(void) {
    static int id = 1;
    return id++;
}

int genAST(ast_node *n, int reg, int parent_ast_op) {
    int leftreg, rightreg;

    switch (n->op) {
        case A_ASSIGN: {
            int r = genAST(n->right, NOREG, n->op);
            genAST(n->left, r, n->op);
            return r;
        }
        case A_IF:
            return gen_if_ast(n);
        case A_WHILE:
            return gen_while_ast(n);
        case A_GLUE:
            genAST(n->left, NOREG, n->op);
            genfreeregs();
            genAST(n->right, NOREG, n->op);
            genfreeregs();
            return NOREG;
        case A_FUNCTION:
            cgfuncpreamble(Gsym[n->v.id].name);
            genAST(n->left, NOREG, n->op);
            cgfuncpostamble();
            return NOREG;
    }

    if (n->left)
        leftreg = genAST(n->left, NOREG, n->op);
    if (n->right)
        rightreg = genAST(n->right, leftreg, n->op);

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
            return cgloadint(n->v.intvalue);
        case A_IDENT:
            return cgloadglob(Gsym[n->v.id].name);
        case A_LVIDENT:
            return cgstorglob(reg, Gsym[n->v.id].name);
        case A_EQ:
        case A_NE:
        case A_LT:
        case A_GT:
        case A_LE:
        case A_GE:
            if (parent_ast_op == A_IF || parent_ast_op == A_WHILE) {
                return cgcompare_and_jump(n->op, leftreg, rightreg, reg);
            }

            return cgcompare_and_set(n->op, leftreg, rightreg);
        case A_PRINT:
            genprintint(leftreg);
            genfreeregs();
            return NOREG;
        default:
            fatalf("unknown operator %d\n", n->op);
    }
}

int gen_if_ast(ast_node *n) {
    int Lfalse, Lend;

    Lfalse = label();
    if (n->right)
        Lend = label();

    genAST(n->left, Lfalse, n->op);
    genfreeregs();

    genAST(n->mid, NOREG, n->op);
    genfreeregs();

    if (n->right)
        cgjump(Lend);

    cglabel(Lfalse);

    if (n->right) {
        genAST(n->right, NOREG, n->op);
        genfreeregs();
        cglabel(Lend);
    }

    return NOREG;
}

int gen_while_ast(ast_node *n) {
    int Lstart, Lend;

    Lstart = label();
    Lend = label();

    cglabel(Lstart);

    genAST(n->left, Lend, n->op);
    genfreeregs();

    genAST(n->right, NOREG, n->op);
    genfreeregs();

    cgjump(Lstart);
    cglabel(Lend);

    return NOREG;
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
