#include <internal/parser/statement.h>

#include <stdlib.h>

#include <internal/global/global.h>
#include <internal/parser/assignment.h>
#include <internal/parser/declaration.h>
#include <internal/parser/print.h>
#include <internal/scanner/token.h>

void statements(void) {
    while (1) {
        switch (Token.token) {
            case T_PRINT:
                print_statement();
                break;
            case T_INT:
                var_declaration();
                break;
            case T_IDENT:
                assignment_statement();
                break;
            case T_EOF:
                return;
            default:
                printf("syntax error, token %d on line %d\n", Token.token, Line);
                exit(1);
        }
    }
}
