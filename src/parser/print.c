//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/parser/print.h>

#include <internal/cg/codegen.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/token.h>

void print_statement(void) {
    ast_node *tree;
    int reg;

    match(T_PRINT, "print");

    tree = binexpr(0);
    reg = genAST(tree, -1);
    genprintint(reg);
    genfreeregs();

    match_semi();
}
