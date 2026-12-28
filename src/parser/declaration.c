#include <internal/parser/statement.h>
#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/parser/module.h>
#include <internal/scanner/scanner.h>
#include <internal/cg/cg.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

ast_node *var_declaration(void)
{
    char name[TEXTLEN + 1];
    source_span name_span;
    int inferred = Token.token == T_VAR || Token.token == T_VAL;
    int mutable = Token.token != T_VAL;
    int type = 0, id;
    ast_node *value = NULL;

    if (inferred)
    {
        scan(&Token);
        name_span = Token.span;
        match_ident();
        strcpy(name, Text);
        if (Token.token == T_COLON)
        {
            scan(&Token);
            type = parse_type();
        }
    }
    else
    {
        type = parse_type();
        name_span = Token.span;
        match_ident();
        strcpy(name, Text);
    }

    if (Token.token == T_ASSIGN)
    {
        scan(&Token);
        // A plain decimal initializer can use the entire declared u64 range.
        if (type == TYPE_U64 && Token.token == T_INTLIT && Token.value > INT64_MAX)
        {
            value = make_typed_leaf(A_INTLIT, (int64_t)Token.value, TYPE_U64);
            value->span = Token.span;
            scan(&Token);
        }
        else
            value = binexpr(0);
    }
    else if (inferred)
    {
        fatalf("%s '%s' needs an initializer on line %d\n", mutable ? "var" : "val", name, Line);
    }
    if (!type && value)
        type = value->type;
    if (type == TYPE_VOID || type == TYPE_NULL || type == 0)
        fatalf("cannot infer a value type for '%s' on line %d\n", name, Line);
    if (type >= TYPE_STRUCT_POINTER_BASE && !value)
        fatalf("managed pointer '%s' needs an initializer on line %d\n", name, Line);
    if (value && !type_compatible(type, value->type))
    {
        diagnostic_at(value->span);
        fatalf("initializer for '%s' expects %s, got %s on line %d\n",
               name, type_name(type), type_name(value->type), Line);
    }
    if (value)
        value = coerce_interface(value, type);
    if (Functionid < 0)
    {
        char full[TEXTLEN + 1];
        if (ModulePrefix[0])
        {
            if (snprintf(full, sizeof(full), "%s__%s", ModulePrefix, name) >= (int)sizeof(full))
                fatalf("global name too long\n");
        }
        else
            strcpy(full, name);
        if (findglob(full) >= 0)
            fatalf("duplicate variable '%s'\n", name);
        id = addglob(full, type, S_VAR, 1);
        if (!CheckMode && !TreeMode)
            genglobsym(full);
    }
    else
    {
        if (findlocl(name) >= 0)
            fatalf("duplicate variable '%s'\n", name);
        id = addlocl(name, type, S_VAR, C_LOCAL, 1, new_local_offset(type));
    }
    declare_symbol(id, name_span, name);
    Gsym[id].mutable = mutable;
    match_semi();
    if (!value)
        return NULL;
    return make_typed_node(A_INIT, make_typed_leaf(A_LVIDENT, id, type), NULL, value, 0, type);
}
