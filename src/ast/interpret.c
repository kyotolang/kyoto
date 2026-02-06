//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/ast/ast.h>

#include <stdio.h>
#include <stdlib.h>
#include <internal/util/util.h>

static char *astops[] = {"+", "-", "*", "/"};

int interpretAST(ast_node *n) {
    int leftval, rightval;

    if (n->left)
        leftval = interpretAST(n->left);
    if (n->right)
        rightval = interpretAST(n->right);

    if (n->op == A_INTLIT)
        printf("int %d\n", n->v.intvalue);
    else
        printf("%d %s %d\n", leftval, astops[n->op - A_ADD], rightval);

    switch (n->op) {
        case A_ADD:
            return leftval + rightval;
        case A_SUBTRACT:
            return leftval - rightval;
        case A_MULTIPLY:
            return leftval * rightval;
        case A_DIVIDE:
            return leftval / rightval;
        case A_INTLIT:
            return n->v.intvalue;
        default:
            fatalf("unknown operator %d\n", n->op);
    }
}
