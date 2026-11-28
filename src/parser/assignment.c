#include <internal/parser/statement.h>
#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

ast_node *deref_assignment_statement(void)
{
    match(T_STAR, "*");
    ast_node *pointer = prefix();
    if (!is_pointer(pointer->type))
        fatalf("* needs a pointer on line %d\n", Line);
    if (pointer->type < TYPE_STRUCT_POINTER_BASE && !UnsafeDepth)
        fatalf("pointer dereference requires unsafe on line %d\n", Line);
    int type = value_at(pointer->type);
    ast_node *target = make_typed_node(A_DEREF, pointer, NULL, NULL, 0, type);
    match(T_ASSIGN, "=");
    ast_node *value = binexpr(0);
    if (!type_compatible(type, value->type))
        fatalf("pointer assignment expects %s, got %s on line %d\n", type_name(type), type_name(value->type), Line);
    value = coerce_interface(value, type);
    match_semi();
    return make_typed_node(A_ASSIGN, target, NULL, value, 0, type);
}

ast_node *assignment_statement(void)
{
    char name[TEXTLEN + 1];
    strcpy(name, Text);
    source_span name_span = Token.span;
    scan(&Token);
    if (Token.token == T_SCOPE)
    {
        scan(&Token);
        match_ident();
        name_span.end = Token.span.end;
        int function = resolve_qualified(name, Text, name_span);
        reference_symbol(function, name_span);
        if (Gsym[function].stype != S_FUNC)
            fatalf("qualified function expected\n");
        ast_node *n = funccall(function);
        match_semi();
        return n;
    }
    int id = resolve_name(name);
    if (id < 0)
    {
        diagnostic_at(name_span);
        fatalf("undeclared variable %s\n", name);
    }
    reference_symbol(id, name_span);
    if (Token.token == T_LPAREN)
    {
        ast_node *n;
        if (Gsym[id].stype == S_FUNC)
            n = funccall(id);
        else if (Gsym[id].stype == S_VAR && is_function_type(Gsym[id].type))
            n = valuecall(make_typed_leaf(A_IDENT, id, Gsym[id].type));
        else
            fatalf("%s is not a function\n", Gsym[id].name);
        match_semi();
        return n;
    }
    if (Token.token == T_LBRACK)
    {
        if (!UnsafeDepth)
            fatalf("pointer indexing requires unsafe on line %d\n", Line);
        if (Gsym[id].stype != S_VAR)
            fatalf("%s is not a variable\n", Gsym[id].name);
        ast_node *base = make_typed_leaf(A_IDENT, id, Gsym[id].type), *index, *address;
        if (!is_pointer(base->type) && !is_array(base->type))
            fatalf("indexing non-pointer\n");
        scan(&Token);
        index = binexpr(0);
        match(T_RBRACK, "]");
        match(T_ASSIGN, "=");
        if (!type_compatible(TYPE_I64, index->type))
            fatalf("index for %s expects i64, got %s on line %d\n",
                   name, type_name(index->type), Line);
        int element_type = is_array(base->type) ? array_element(base->type) : value_at(base->type);
        if (!is_array(base->type))
            address = make_typed_node(A_ADD, base, NULL, make_unary(A_SCALE, index, type_size(element_type)), 0, base->type);
        ast_node *value = binexpr(0);
        if (!type_compatible(element_type, value->type))
        {
            diagnostic_at(value->span);
            fatalf("assignment to %s[] expects %s, got %s on line %d\n",
                   name, type_name(element_type), type_name(value->type), Line);
        }
        ast_node *target = is_array(base->type) ? make_typed_node(A_ARRAYINDEX, base, NULL, index, 0, element_type)
                                               : make_typed_node(A_DEREF, address, NULL, NULL, 0, element_type);
        ast_node *n = make_typed_node(A_ASSIGN, target, NULL, coerce_interface(value, element_type), 0, element_type);
        match_semi();
        return n;
    }
    if (Token.token == T_DOT)
    {
        if (Gsym[id].stype == S_VAR && is_interface(Gsym[id].type))
        {
            scan(&Token);
            if (Token.token != T_IDENT)
                fatalf("interface method expected on line %d\n", Line);
            char method[TEXTLEN + 1];
            strcpy(method, Text);
            source_span span = Token.span;
            scan(&Token);
            ast_node *call = interface_call(make_typed_leaf(A_IDENT, id, Gsym[id].type), method, span);
            match_semi();
            return call;
        }
        if (Gsym[id].stype != S_VAR || Gsym[id].type < TYPE_STRUCT_BASE)
            fatalf("field assignment needs a struct variable\n");
        int layout = (is_pointer(Gsym[id].type) ? value_at(Gsym[id].type) : Gsym[id].type) - TYPE_STRUCT_BASE;
        scan(&Token);
        if (Token.token != T_IDENT)
            fatalf("field name expected\n");
        char member[TEXTLEN + 1];
        strcpy(member, Text);
        source_span member_span = Token.span;
        scan(&Token);
        if (Token.token == T_LPAREN)
        {
            ast_node *receiver = make_typed_leaf(A_IDENT, id, Gsym[id].type);
            ast_node *call = methodcall(layout, member, receiver, member_span);
            match_semi();
            return call;
        }
        int field = find_field(layout, member);
        if (field < 0)
            fatalf("unknown field %s\n", member);
        if (!field_visible(layout, field, ModulePrefix))
            fatalf("field %s is private on line %d\n", member, Line);
        if (Gsym[id].type == TYPE_STRUCT_BASE + findglob("std__string__string"))
            fatalf("string fields are read-only on line %d\n", Line);
        reference_field(layout, field, member_span);
        int type = struct_field_type(layout, field);
        match(T_ASSIGN, "=");
        ast_node *target = make_typed_node(A_FIELD, make_typed_leaf(A_IDENT, id, Gsym[id].type),
                                           NULL, NULL, struct_field_offset(layout, field), type);
        ast_node *value = binexpr(0);
        if (!type_compatible(type, value->type))
        {
            diagnostic_at(value->span);
            fatalf("assignment to field %s expects %s, got %s on line %d\n",
                   struct_field_name(layout, field), type_name(type), type_name(value->type), Line);
        }
        match_semi();
        return make_typed_node(A_ASSIGN, target, NULL, coerce_interface(value, type), 0, type);
    }
    if (Gsym[id].stype != S_VAR)
        fatalf("%s is not a variable\n", Gsym[id].name);
    if (!Gsym[id].mutable)
    {
        diagnostic_at(name_span);
        fatalf("cannot reassign val '%s' on line %d\n", name, Line);
    }
    match(T_ASSIGN, "=");
    ast_node *value = binexpr(0);
    if (!type_compatible(Gsym[id].type, value->type))
    {
        diagnostic_at(value->span);
        fatalf("assignment to %s expects %s, got %s on line %d\n",
               name, type_name(Gsym[id].type), type_name(value->type), Line);
    }
    ast_node *n = make_typed_node(A_ASSIGN, make_typed_leaf(A_LVIDENT, id, Gsym[id].type), NULL, coerce_interface(value, Gsym[id].type), 0, Gsym[id].type);
    match_semi();
    return n;
}
