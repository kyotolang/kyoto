#include <stdlib.h>
#include <string.h>
#include <sys/errno.h>

#define extern_
#include <internal/global/global.h>
#undef extern_

#include <internal/cg/codegen.h>
#include <internal/parser/statement.h>
#include <internal/scanner/scanner.h>
#include <internal/util/util.h>

static void init(void) {
    Line = 1;
    Putback = 0;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fatalf("usage: %s <file>\n", argv[0]);
    }

    init();

    ast_node *tree;

    if ((Infile = fopen(argv[1], "r")) == NULL) {
        fatalf("unable to open file '%s': %s\n", argv[1], strerror(errno));
    }

    if ((Outfile = fopen("out.s", "w")) == NULL) {
        fatalf("unable to create 'out.s': %s\n", strerror(errno));
    }


    scan(&Token);
    genpreamble();
    while (1) {
        tree = function_declaration();
        genAST(tree, NOREG, 0);
        if (Token.token == T_EOF) {
            break;
        }
    }

    fclose(Outfile);

    return 0;
}
