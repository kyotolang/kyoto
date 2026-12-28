#include <stdio.h>
#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/parser/parser.h>
#include <internal/parser/statement.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

void struct_declaration(void)
{
    char name[TEXTLEN + 1], field[TEXTLEN + 1];
    match(T_STRUCT, "struct");
    source_span name_span = Token.span;
    match_ident();
    if (ModulePrefix[0])
    {
        if (snprintf(name, sizeof(name), "%s__%s", ModulePrefix, Text) >= (int)sizeof(name))
            fatalf("struct name too long\n");
    }
    else
        strcpy(name, Text);
    int id = add_struct(name, ModulePrefix);
    declare_symbol(id, name_span, Text);
    if (Token.token == T_LT)
    {
        scan(&Token);
        for (;;)
        {
            if (Token.token != T_IDENT)
                fatalf("generic parameter expected on line %d\n", Line);
            add_generic_parameter(id, Text);
            scan(&Token);
            constrain_parameter(id, parse_constraint());
            if (Token.token != T_COMMA)
                break;
            scan(&Token);
        }
        match(T_GT, ">");
        begin_generic_struct(id);
    }
    match_lbrace();
    while (Token.token != T_RBRACE)
    {
        int is_private = Token.token == T_PRIVATE;
        if (is_private)
            scan(&Token);
        source_span field_span = Token.span;
        match_ident();
        strcpy(field, Text);
        match(T_COLON, ":");
        int type = parse_type();
        if (type == TYPE_VOID)
            fatalf("void field %s\n", field);
        add_field(id, field, type, is_private, field_span);
        match_semi();
    }
    match_rbrace();
    end_generic_struct();
}
