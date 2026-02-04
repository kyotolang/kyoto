#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <sys/errno.h>

#include <internal/global/global.h>

#ifndef TEST_SRC_DIR
#define TEST_SRC_DIR "tests/scanner"
#endif // TEST_SRC_DIR

struct expected {
    const char *file;
    struct token tokens[64];
    int token_count;
};

struct expected tests[] = {
    {
        "input1.kn",
        { {T_INTLIT, 2}, {T_PLUS}, {T_INTLIT, 3}, {T_MUL}, {T_INTLIT, 5}, {T_MINUS}, {T_INTLIT, 8}, {T_DIV}, {T_INTLIT, 3} },
        9
    },
    {
        "input2.kn",
        { {T_INTLIT, 13}, {T_MINUS}, {T_INTLIT, 6}, {T_PLUS}, {T_INTLIT, 4}, {T_MUL}, {T_INTLIT, 5}, {T_PLUS}, {T_INTLIT, 8}, {T_DIV}, {T_INTLIT, 3} },
        11
    },
    {
        "input3.kn",
        { {T_INTLIT,12}, {T_INTLIT,34}, {T_PLUS}, {T_MINUS}, {T_INTLIT,56}, {T_MUL}, {T_DIV}, {T_MINUS}, {T_MINUS}, {T_INTLIT,8}, {T_PLUS}, {T_MUL}, {T_INTLIT,2} },
        13
    }
};

static void init(void) {
    Line = 1;
    Putback = '\n';
}

int main(int argc, char *argv[]) {
    int test_index = -1;

    if (argc > 1) {
        test_index = atoi(argv[1]);
        if (test_index < 0 || test_index >= sizeof(tests)/sizeof(tests[0])) {
            fprintf(stderr, "Invalid test index: %d\n", test_index);
            return 1;
        }
    }

    char path[512];

    for (size_t i = 0; i < sizeof(tests)/sizeof(tests[0]); i++) {
        if (test_index != -1 && i != test_index) {
            continue;
        }

        snprintf(path, sizeof(path), "%s/%s", TEST_SRC_DIR, tests[i].file);
        if ((Infile = fopen(path, "r")) == NULL) {
            fprintf(stderr, "unable to open file %s: %s\n", path, strerror(errno));
            exit(1);
        }

        init();

        struct token t;
        int idx = 0;
        while (scan(&t)) {
            assert(idx < tests[i].token_count);
            const struct token expected = tests[i].tokens[idx];

            assert(t.token == expected.token);
            if (t.token == T_INTLIT) {
                assert(t.value == expected.value);
            }
            idx++;
        }
        assert(idx == tests[i].token_count);
    }

    printf("all scanner tests passed!\n");
    return 0;
}