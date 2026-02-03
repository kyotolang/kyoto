#include <stdlib.h>
#include <string.h>
#include <sys/errno.h>

#define extern_
#include <global/global.h>
#undef extern_

#include <scanner/scanner.h>
#include <ast/ast.h>
#include <statement/statement.h>

static void init(void) {
    Line = 1;
    Putback = '\n';
}

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("usage: %s <file>\n", argv[0]);
        exit(1);
    }

    init();

    if ((Infile = fopen(argv[1], "r")) == NULL) {
        fprintf(stderr, "unable to open file %s: %s\n", argv[1], strerror(errno));
        exit(1);
    }

    if ((Outfile = fopen("out.s", "w")) == NULL) {
        fprintf(stderr, "unable to create out.s: %s\n", strerror(errno));
        exit(1);
    }


    scan(&Token);
    genpreamble();
    statements();
    genpostamble();

    fclose(Outfile);
    exit(0);

    return 0;
}
