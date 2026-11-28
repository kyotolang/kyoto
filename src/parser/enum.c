#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/parser/statement.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

void enum_declaration(void)
{
    match(T_ENUM, "enum");
    source_span name_span = Token.span;
    match_ident();
    char name[TEXTLEN + 1];
    if (ModulePrefix[0])
    {
        if (snprintf(name, sizeof(name), "%s__%s", ModulePrefix, Text) >= (int)sizeof(name))
            fatalf("enum name too long\n");
    }
    else
        strcpy(name, Text);
    int id = add_enum(name);
    declare_symbol(id, name_span, Text);
    match_lbrace();
    while (Token.token != T_RBRACE)
    {
        if (Token.token != T_IDENT)
            fatalf("enum variant expected on line %d\n", Line);
        add_enum_variant(id, Text);
        scan(&Token);
        if (Token.token != T_COMMA)
            break;
        scan(&Token);
    }
    if (!enum_variant_count(id))
        fatalf("enum %s needs a variant\n", name);
    match_rbrace();
}

void union_declaration(void)
{
    match(T_UNION, "union");
    source_span name_span = Token.span;
    match_ident();
    char name[TEXTLEN + 1];
    if (ModulePrefix[0])
    {
        if (snprintf(name, sizeof(name), "%s__%s", ModulePrefix, Text) >= (int)sizeof(name))
            fatalf("union name too long\n");
    }
    else
        strcpy(name, Text);
    int id = add_union(name);
    declare_symbol(id, name_span, Text);
    match_lbrace();
    while (Token.token != T_RBRACE)
    {
        if (Token.token != T_IDENT)
            fatalf("union variant expected on line %d\n", Line);
        char variant[TEXTLEN + 1];
        strcpy(variant, Text);
        scan(&Token);
        int type = TYPE_VOID;
        if (Token.token == T_COLON)
        {
            scan(&Token);
            type = parse_type();
            if (type == TYPE_VOID)
                fatalf("void union payload is not supported\n");
        }
        add_union_variant(id, variant, type);
        match_semi();
    }
    if (!union_variant_count(id))
        fatalf("union %s needs a variant\n", name);
    match_rbrace();
}
