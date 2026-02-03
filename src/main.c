#include <stdlib.h>

#include <scanner/scanner.h>

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: %s <file>\n", argv[0]);
        exit(1);
    }

    FILE *file = fopen(argv[1], "r");

    init(file);

    scanfile();

    fclose(file);

    return 0;
}
