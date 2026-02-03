#include <stdlib.h>

#define extern_
#include "global/global.h"
#undef extern_

#include <scanner/scanner.h>
#include "ast/ast.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("usage: %s <file>\n", argv[0]);
        exit(1);
    }

    FILE *file = fopen(argv[1], "r");

    init(file);

    scan(&Token);

    struct ast_node *n = binexpr();

    printf("%d", interpretAST(n));

    fclose(file);

    return 0;
}
