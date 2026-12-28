#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/parser/parser.h>
#include <internal/parser/statement.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

void interface_declaration(void)
{
    match(T_INTERFACE, "interface");
    source_span span = Token.span;
    match_ident();
    char name[TEXTLEN + 1];
    if (ModulePrefix[0])
    {
        if (snprintf(name, sizeof(name), "%s__%s", ModulePrefix, Text) >= (int)sizeof(name))
            fatalf("interface name too long\n");
    }
    else
        strcpy(name, Text);
    int id = add_interface(name);
    declare_symbol(id, span, Text);
    match_lbrace();
    while (Token.token != T_RBRACE)
    {
        match(T_FUNCTION, "function");
        match_ident();
        char method[TEXTLEN + 1];
        strcpy(method, Text);
        match(T_LPAREN, "(");
        int params[MAX_PARAMS - 1], count = 0;
        while (Token.token != T_RPAREN)
        {
            if (count == MAX_PARAMS - 1)
                fatalf("at most 31 interface method parameters are supported\n");
            params[count++] = parse_type();
            if (Token.token != T_COMMA)
                break;
            scan(&Token);
        }
        match(T_RPAREN, ")");
        int result = TYPE_VOID;
        if (Token.token == T_ARROW)
        {
            scan(&Token);
            result = parse_type();
        }
        add_interface_method(id, method, params, count, result);
        match_semi();
    }
    match_rbrace();
}
