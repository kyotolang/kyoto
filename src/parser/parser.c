#include <internal/parser/parser.h>
#include <stdlib.h>
#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

int arithop(int token)
{
    switch (token)
    {
    case T_PLUS:
        return A_ADD;
    case T_MINUS:
        return A_SUBTRACT;
    case T_STAR:
        return A_MULTIPLY;
    case T_SLASH:
        return A_DIVIDE;
    case T_PERCENT:
        return A_MODULO;
    case T_EQ:
        return A_EQ;
    case T_NE:
        return A_NE;
    case T_LT:
        return A_LT;
    case T_LE:
        return A_LE;
    case T_GT:
        return A_GT;
    case T_GE:
        return A_GE;
    default:
        fatalf("unknown binary operator on line %d\n", Line);
    }
}

static int precedence(int t)
{
    switch (t)
    {
    case T_OR:
        return 1;
    case T_AND:
        return 2;
    case T_EQ:
    case T_NE:
        return 3;
    case T_LT:
    case T_LE:
    case T_GT:
    case T_GE:
        return 4;
    case T_PLUS:
    case T_MINUS:
        return 5;
    case T_STAR:
    case T_SLASH:
    case T_PERCENT:
        return 6;
    default:
        return 0;
    }
}

static ast_node *args_until(int end)
{
    ast_node *args = NULL;
    if (Token.token == end)
        return NULL;
    for (;;)
    {
        ast_node *arg = binexpr(0);
        args = args ? make_node(A_GLUE, args, NULL, arg, 0) : arg;
        if (Token.token != T_COMMA)
            break;
        scan(&Token);
    }
    return args;
}

static int argument_count(ast_node *args)
{
    if (!args)
        return 0;
    if (args->op == A_GLUE)
        return argument_count(args->left) + argument_count(args->right);
    return 1;
}

static ast_node *enum_member(int id)
{
    match(T_SCOPE, "::");
    if (Token.token != T_IDENT)
        fatalf("enum variant expected on line %d\n", Line);
    int value = enum_variant_value(id, Text);
    if (value < 0)
        fatalf("unknown variant %s in %s on line %d\n", Text, Gsym[id].name, Line);
    scan(&Token);
    return make_typed_leaf(A_INTLIT, value, TYPE_ENUM_BASE + id);
}

static ast_node *union_member(int id)
{
    match(T_SCOPE, "::");
    if (Token.token != T_IDENT)
        fatalf("union variant expected on line %d\n", Line);
    int variant = union_variant(id, Text);
    if (variant < 0)
        fatalf("unknown variant %s in %s on line %d\n", Text, Gsym[id].name, Line);
    scan(&Token);
    match(T_LPAREN, "(");
    int payload_type = union_variant_type(id, variant);
    ast_node *payload = NULL;
    if (payload_type != TYPE_VOID)
    {
        payload = binexpr(0);
        if (!type_compatible(payload_type, payload->type))
            fatalf("union variant payload expects %s, got %s on line %d\n",
                   type_name(payload_type), type_name(payload->type), Line);
    }
    match(T_RPAREN, ")");
    if (payload)
        payload = coerce_interface(payload, payload_type);
    return make_typed_node(A_UNIONNEW, payload, NULL, NULL, variant, TYPE_UNION_BASE + id);
}

ast_node *coerce_interface(ast_node *value, int expected)
{
    if (is_float(expected) && expected != value->type && (is_integer(value->type) || is_float(value->type)))
        return make_typed_node(A_NUMCAST, value, NULL, NULL, 0, expected);
    if (is_stringable(expected) && value->type != expected)
        return make_typed_node(A_STRINGABLEBOX, value, NULL, NULL, find_string_override(value->type), expected);
    if (is_interface(expected) && value->type != expected && value->type != TYPE_NULL)
        return make_typed_node(A_INTERFACEBOX, value, NULL, NULL, expected - TYPE_INTERFACE_BASE, expected);
    return value;
}

static void check_arg_type(ast_node **argument, int expected, int index, const char *name)
{
    ast_node *arg = *argument;
    int actual = arg->type;
    int string_id = findglob("std__string__string");
    if (string_id >= 0 && expected == TYPE_STRUCT_BASE + string_id &&
        (is_integer(actual) || is_float(actual) || actual == TYPE_BOOL ||
         is_builtin_sum(actual) || is_stringable(actual)))
    {
        *argument = is_stringable(actual) ?
            make_typed_node(A_INTERFACECALL, arg, NULL, NULL,
                            interface_method(actual - TYPE_INTERFACE_BASE, "to_string"), expected) :
            make_typed_node(A_TOSTRING, arg, NULL, NULL, 0, expected);
        return;
    }
    if (!type_compatible(expected, actual))
    {
        diagnostic_at(arg->span);
        fatalf("argument %d to %s expects %s, got %s on line %d\n",
               index + 1, name, type_name(expected), type_name(actual), Line);
    }
    *argument = coerce_interface(*argument, expected);
}

static void check_arg(ast_node **argument, const struct symtable *function, int *position)
{
    ast_node *arg = *argument;
    if (arg->op == A_GLUE)
    {
        check_arg(&arg->left, function, position);
        check_arg(&arg->right, function, position);
        return;
    }
    int index = (*position)++;
    if (index >= function->nparams)
    {
        diagnostic_at(arg->span);
        fatalf("too many arguments to %s on line %d\n", function->name, Line);
    }
    check_arg_type(argument, function->param_types[index], index, function->name);
}

static void check_value_args(ast_node **argument, int type, int *position)
{
    ast_node *arg = *argument;
    if (arg->op == A_GLUE)
    {
        check_value_args(&arg->left, type, position);
        check_value_args(&arg->right, type, position);
        return;
    }
    int index = (*position)++;
    if (index >= function_param_count(type))
        fatalf("too many function value arguments on line %d\n", Line);
    check_arg_type(argument, function_param_type(type, index), index, "function value");
}

ast_node *valuecall(ast_node *callee)
{
    int type = callee->type;
    if (!is_function_type(type))
        fatalf("call target is not a function value on line %d\n", Line);
    if (function_is_unsafe(type) && !UnsafeDepth)
        fatalf("call to unsafe function value requires unsafe on line %d\n", Line);
    match(T_LPAREN, "(");
    ast_node *args = args_until(T_RPAREN);
    int count = 0;
    if (args)
        check_value_args(&args, type, &count);
    if (count != function_param_count(type))
        fatalf("function value expects %d arguments, got %d on line %d\n",
               function_param_count(type), count, Line);
    match(T_RPAREN, ")");
    return make_typed_node(A_CALLVALUE, callee, NULL, args, type, function_result_type(type));
}

static int infer_type_arguments(int pattern, int actual, int *types)
{
    if (!has_type_parameter(pattern) || actual == TYPE_NULL)
        return 1;
    if (is_type_parameter(pattern))
    {
        int index = pattern - TYPE_PARAM_BASE;
        if (types[index])
            return types[index] == actual;
        if (actual != TYPE_VOID)
            types[index] = actual;
        return 1;
    }
    if (is_pointer(pattern) && is_pointer(actual))
        return infer_type_arguments(value_at(pattern), value_at(actual), types);
    if (is_function_type(pattern) && is_function_type(actual) &&
        function_param_count(pattern) == function_param_count(actual))
    {
        for (int i = 0; i < function_param_count(pattern); i++)
            if (!infer_type_arguments(function_param_type(pattern, i), function_param_type(actual, i), types))
                return 0;
        return infer_type_arguments(function_result_type(pattern), function_result_type(actual), types);
    }
    if ((is_union(pattern) && is_union(actual)) ||
        (pattern >= TYPE_STRUCT_BASE && pattern < TYPE_STRUCT_POINTER_BASE &&
         actual >= TYPE_STRUCT_BASE && actual < TYPE_STRUCT_POINTER_BASE))
    {
        int base = is_union(pattern) ? TYPE_UNION_BASE : TYPE_STRUCT_BASE;
        int p = pattern - base, a = actual - base;
        int expected[4], given[4];
        int count = generic_struct_arguments(p, expected);
        if (count && generic_struct_origin(p) == generic_struct_origin(a))
        {
            generic_struct_arguments(a, given);
            for (int i = 0; i < count; i++)
                if (!infer_type_arguments(expected[i], given[i], types))
                    return 0;
        }
    }
    return 1;
}

static void infer_call_arguments(ast_node *arg, const struct symtable *function, int *types, int *position)
{
    if (!arg)
        return;
    if (arg->op == A_GLUE)
    {
        infer_call_arguments(arg->left, function, types, position);
        infer_call_arguments(arg->right, function, types, position);
        return;
    }
    int index = (*position)++;
    if (!infer_type_arguments(function->param_types[index], arg->type, types))
    {
        diagnostic_at(arg->span);
        fatalf("conflicting types inferred for %s; specify type arguments explicitly\n", function->name);
    }
}

ast_node *funccall(int id)
{
    if (Gsym[id].unsafe_fn && !UnsafeDepth)
        fatalf("call to unsafe function %s requires unsafe on line %d\n", Gsym[id].name, Line);
    struct symtable signature = Gsym[id];
    int types[4] = {0};
    int explicit_types = signature.type_params && Token.token == T_LT;
    if (explicit_types)
        parse_type_arguments(types, signature.type_params);
    match(T_LPAREN, "(");
    ast_node *args = args_until(T_RPAREN);
    int count = argument_count(args);
    if (signature.default_argument && count == signature.nparams - 1)
    {
        ast_node *value = signature.default_argument;
        value = make_typed_leaf(A_STRLIT, value->v.intvalue, value->type);
        value->svalue = signature.default_argument->svalue;
        args = args ? make_node(A_GLUE, args, NULL, value, 0) : value;
        count++;
    }
    if (count != signature.nparams)
        fatalf("%s expects %d arguments, got %d on line %d\n",
               signature.name, signature.nparams, count, Line);
    if (signature.type_params)
    {
        int dependent = 0, position = 0;
        if (!explicit_types)
            infer_call_arguments(args, &signature, types, &position);
        for (int i = 0; i < signature.type_params; i++)
        {
            if (!types[i])
                fatalf("cannot infer type argument %d to %s; specify type arguments explicitly\n",
                       i + 1, signature.name);
            if (types[i] == TYPE_VOID)
                fatalf("void cannot be used as a function type argument on line %d\n", Line);
            dependent |= has_type_parameter(types[i]);
        }
        if (!dependent)
        {
            id = specialize_generic_function(id, types);
            signature = Gsym[id];
        }
        else
        {
            for (int i = 0; i < signature.nparams; i++)
                signature.param_types[i] = substitute_type(signature.param_types[i], types, signature.type_params);
            signature.type = substitute_type(signature.type, types, signature.type_params);
        }
    }
    int position = 0;
    if (args)
        check_arg(&args, &signature, &position);
    ast_node *n = make_typed_node(A_FUNCCALL, args, NULL, NULL, id, signature.type);
    match(T_RPAREN, ")");
    return n;
}
ast_node *bind_method(int struct_id, const char *name, ast_node *receiver, source_span span, ast_node *extra)
{
    int receiver_pointer = receiver->type == pointer_to(TYPE_STRUCT_BASE + struct_id);
    int id = find_method(struct_id, name, receiver_pointer);
    if (id < 0)
        id = find_method(struct_id, name, !receiver_pointer);
    if (id < 0)
    {
        diagnostic_at(span);
        fatalf("unknown method %s on line %d\n", name, Line);
    }
    if (Gsym[id].method_private && strcmp(struct_module(struct_id), ModulePrefix))
    {
        diagnostic_at(span);
        fatalf("method %s is private on line %d\n", name, Line);
    }
    if (Gsym[id].unsafe_fn && !UnsafeDepth)
        fatalf("call to unsafe method %s requires unsafe on line %d\n", name, Line);
    if (Gsym[id].method_pointer && !receiver_pointer)
        receiver = make_typed_node(A_ADDR, receiver, NULL, NULL, 0, pointer_to(receiver->type));
    else if (!Gsym[id].method_pointer && receiver_pointer)
        receiver = make_typed_node(A_DEREF, receiver, NULL, NULL, 0, value_at(receiver->type));
    reference_symbol(id, span);
    ast_node *args = extra ? make_node(A_GLUE, receiver, NULL, extra, 0) : receiver;
    int count = 0;
    check_arg(&args, &Gsym[id], &count);
    if (count != Gsym[id].nparams)
        fatalf("%s expects %d arguments, got %d on line %d\n", name, Gsym[id].nparams - 1, count - 1, Line);
    return make_typed_node(A_FUNCCALL, args, NULL, NULL, id, Gsym[id].type);
}

ast_node *methodcall(int struct_id, const char *name, ast_node *receiver, source_span span)
{
    match_lparen();
    ast_node *extra = args_until(T_RPAREN);
    match_rparen();
    return bind_method(struct_id, name, receiver, span, extra);
}

static void check_interface_args(ast_node **argument, int iface, int method, int *count)
{
    ast_node *arg = *argument;
    if (!arg)
        return;
    if (arg->op == A_GLUE)
    {
        check_interface_args(&arg->left, iface, method, count);
        check_interface_args(&arg->right, iface, method, count);
        return;
    }
    int index = (*count)++;
    const char *name = interface_method_name(iface, method);
    if (index >= interface_method_param_count(iface, method))
        fatalf("too many arguments to interface method %s on line %d\n", name, Line);
    check_arg_type(argument, interface_method_param_type(iface, method, index), index, name);
}

ast_node *interface_call(ast_node *receiver, const char *name, source_span span)
{
    int id = receiver->type - TYPE_INTERFACE_BASE;
    int method = interface_method(id, name);
    if (method < 0)
    {
        diagnostic_at(span);
        fatalf("unknown interface method %s on line %d\n", name, Line);
    }
    match(T_LPAREN, "(");
    ast_node *args = args_until(T_RPAREN);
    int count = 0;
    check_interface_args(&args, id, method, &count);
    if (count != interface_method_param_count(id, method))
        fatalf("interface method %s expects %d arguments on line %d\n", name, interface_method_param_count(id, method), Line);
    match(T_RPAREN, ")");
    return make_typed_node(A_INTERFACECALL, receiver, NULL, args, method, interface_method_result(id, method));
}

ast_node *member_call(ast_node *receiver, const char *name, source_span span)
{
    int type = receiver->type;
    int to_string = !strcmp(name, "to_string");
    if (is_interface(type) && (!to_string || interface_method(type - TYPE_INTERFACE_BASE, name) >= 0))
        return interface_call(receiver, name, span);

    int base = is_pointer(type) ? value_at(type) : type;
    if (to_string && type != TYPE_VOID && find_string_override(type) < 0)
    {
        match_lparen();
        match_rparen();
        return make_typed_node(A_TOSTRING, receiver, NULL, NULL, 0,
                               TYPE_STRUCT_BASE + findglob("std__string__string"));
    }
    if (base < TYPE_STRUCT_BASE || base >= TYPE_STRUCT_BASE + NSYMBOLS)
        fatalf("method access needs a struct on line %d\n", Line);
    return methodcall(base - TYPE_STRUCT_BASE, name, receiver, span);
}

ast_node *syscall_call(void)
{
    if (WindowsTarget)
        fatalf("Linux syscall is unavailable on the Windows target on line %d\n", Line);
    if (!UnsafeDepth)
        fatalf("syscall requires unsafe on line %d\n", Line);
    source_span call_span = Token.span;
    match(T_SYSCALL, "syscall");
    match(T_LPAREN, "(");
    ast_node *n = make_typed_node(A_SYSCALL, args_until(T_RPAREN), NULL, NULL, 0, TYPE_I64);
    if (argument_count(n->left) < 1 || argument_count(n->left) > 7)
    {
        diagnostic_at(call_span);
        fatalf("syscall expects 1..7 arguments\n");
    }
    match(T_RPAREN, ")");
    return n;
}

static ast_node *struct_literal(int id)
{
    ast_node *fields = NULL;
    uint32_t initialized = 0;
    match_lbrace();
    while (Token.token != T_RBRACE)
    {
        if (Token.token != T_IDENT)
            fatalf("field name expected in %s on line %d\n", Gsym[id].name, Line);
        int i = find_field(id, Text);
        if (i < 0)
            fatalf("unknown field %s in %s on line %d\n", Text, Gsym[id].name, Line);
        uint32_t bit = UINT32_C(1) << i;
        if (initialized & bit)
            fatalf("duplicate initializer for field %s on line %d\n", Text, Line);
        initialized |= bit;
        if (!field_visible(id, i, ModulePrefix))
            fatalf("field %s is private on line %d\n", Text, Line);
        reference_field(id, i, Token.span);
        scan(&Token);
        match(T_COLON, ":");
        ast_node *value = binexpr(0);
        int field_type = struct_field_type(id, i);
        if (!type_compatible(field_type, value->type))
        {
            diagnostic_at(value->span);
            fatalf("field %s expects %s, got %s on line %d\n",
                   struct_field_name(id, i), type_name(field_type), type_name(value->type), Line);
        }
        ast_node *init = make_typed_node(A_FIELDINIT, NULL, NULL, coerce_interface(value, field_type),
                                         struct_field_offset(id, i), field_type);
        fields = fields ? make_node(A_GLUE, fields, NULL, init, 0) : init;
        if (Token.token != T_COMMA)
            break;
        scan(&Token);
    }
    match_rbrace();
    for (int i = 0; i < struct_field_count(id); i++)
    {
        if (initialized & (UINT32_C(1) << i))
            continue;
        int type = struct_field_type(id, i);
        if (!is_union(type) && (type < TYPE_STRUCT_BASE || type >= TYPE_STRUCT_BASE + NSYMBOLS))
            continue;
        ast_node *init = make_typed_node(A_FIELDINIT, NULL, NULL, make_zero_value(type),
                                         struct_field_offset(id, i), type);
        fields = fields ? make_node(A_GLUE, fields, NULL, init, 0) : init;
    }
    int type = TYPE_STRUCT_BASE + id;
    return make_typed_node(A_STRUCTLIT, fields, NULL, NULL, new_local_offset(type), type);
}

ast_node *primary(void)
{
    ast_node *n;
    int id;
    if (Token.token == T_FUNCTION)
        return anonymous_function();
    if (Token.token == T_INTLIT)
    {
        if (Token.value > INT64_MAX)
            fatalf("integer literal out of i64 range on line %d\n", Line);
        n = make_typed_leaf(A_INTLIT, Token.value, TYPE_I64);
        scan(&Token);
        return n;
    }
    if (Token.token == T_FLOATLIT)
    {
        n = make_typed_leaf(A_INTLIT, (int64_t)Token.value,
                            TYPE_F64);
        scan(&Token);
        return n;
    }
    if (Token.token == T_TRUE || Token.token == T_FALSE)
    {
        n = make_typed_leaf(A_INTLIT, Token.token == T_TRUE, TYPE_BOOL);
        scan(&Token);
        return n;
    }
    if (Token.token == T_NULL)
    {
        n = make_typed_leaf(A_INTLIT, 0, TYPE_NULL);
        scan(&Token);
        return n;
    }
    if (Token.token == T_STRING)
    {
        int id = findglob("std__string__string"), length = Token.value;
        if (id < 0)
            fatalf("standard string type is unavailable\n");
        n = make_typed_leaf(A_STRLIT, length, TYPE_STRUCT_BASE + id);
        n->svalue = malloc(length + 1);
        if (!n->svalue)
            fatalf("out of memory\n");
        memcpy(n->svalue, Text, length + 1);
        scan(&Token);
        return n;
    }
    if (Token.token == T_SYSCALL)
        return syscall_call();
    if (Token.token == T_IDENT)
    {
        char name[TEXTLEN + 1];
        strcpy(name, Text);
        source_span name_span = Token.span;
        scan(&Token);
        int local_enum = resolve_name(name);
        if (Token.token == T_LT && builtin_union(name) >= 0 && local_enum < 0)
            return union_member(parse_generic_instance(builtin_union(name)));
        if (Token.token == T_LPAREN && local_enum >= 0 &&
            !strcmp(Gsym[local_enum].name, "std__string__recover"))
        {
            match_lparen();
            if (Token.token == T_RPAREN)
            {
                match_rparen();
                return make_typed_leaf(A_RECOVER, 0, TYPE_STRUCT_BASE + findglob("panic_event"));
            }
            ast_node *handler = binexpr(0);
            match_rparen();
            if (handler->op != A_FUNCCALL && handler->op != A_CALLVALUE && handler->op != A_INTERFACECALL)
            {
                int type = handler->type;
                if (!is_function_type(type) || function_param_count(type) ||
                    (function_is_unsafe(type) && !UnsafeDepth))
                    fatalf("recover expects a call or a function with no arguments\n");
                handler = make_typed_node(A_CALLVALUE, handler, NULL, NULL, type, function_result_type(type));
            }
            return make_typed_node(A_RECOVER, handler, NULL, NULL, 0, TYPE_UNION_BASE + local_enum);
        }
        if (local_enum < 0 && (!strcmp(ModulePrefix, "std__atomic") || !strcmp(ModulePrefix, "std__unsafe__parking")))
        {
            static const struct { const char *module, *name; enum runtime_call id; int count; } primitive_calls[] = {
                { "std__atomic", "__runtime_atomic_load", RUNTIME_ATOMIC_LOAD, 1 },
                { "std__atomic", "__runtime_atomic_store", RUNTIME_ATOMIC_STORE, 2 },
                { "std__atomic", "__runtime_atomic_exchange", RUNTIME_ATOMIC_EXCHANGE, 2 },
                { "std__atomic", "__runtime_atomic_compare_exchange", RUNTIME_ATOMIC_COMPARE_EXCHANGE, 3 },
                { "std__atomic", "__runtime_atomic_fetch_add", RUNTIME_ATOMIC_FETCH_ADD, 2 },
                { "std__unsafe__parking", "__runtime_park_until", RUNTIME_PARK_UNTIL, 2 },
                { "std__unsafe__parking", "__runtime_wake_value", RUNTIME_WAKE_VALUE, 2 },
            };
            for (size_t i = 0; i < sizeof(primitive_calls) / sizeof(primitive_calls[0]); i++)
                if (!strcmp(name, primitive_calls[i].name) && !strcmp(ModulePrefix, primitive_calls[i].module))
                {
                    if (!UnsafeDepth)
                        fatalf("runtime synchronization requires unsafe\n");
                    match_lparen();
                    ast_node *args = args_until(T_RPAREN);
                    match_rparen();
                    if (argument_count(args) != primitive_calls[i].count)
                        fatalf("invalid runtime synchronization argument count\n");
                    return make_typed_node(A_SYSCALL, args, NULL, NULL, primitive_calls[i].id, TYPE_I64);
                }
        }
        if (local_enum < 0 && !strcmp(ModulePrefix, "std__unsafe__mem") &&
            !strcmp(name, "__runtime_item_bytes"))
        {
            if (!UnsafeDepth)
                fatalf("item byte access requires unsafe on line %d\n", Line);
            match_lparen();
            ast_node *base = binexpr(0);
            match(T_COMMA, ",");
            ast_node *index = binexpr(0);
            match_rparen();
            if (!is_pointer(base->type) || value_at(base->type) == TYPE_VOID)
                fatalf("item byte access expects a pointer to a value on line %d\n", Line);
            if (!is_integer(index->type))
                fatalf("item byte access expects an integer index on line %d\n", Line);
            int stride = storage_size(value_at(base->type));
            return make_typed_node(A_ADD, base, NULL, make_unary(A_SCALE, index, stride), 0, pointer_to(TYPE_U8));
        }
        if (local_enum < 0 && !strcmp(ModulePrefix, "std__unsafe__mem") &&
            !strcmp(name, "__runtime_item_size"))
        {
            int type;
            parse_type_arguments(&type, 1);
            if (type == TYPE_VOID)
                fatalf("item size expects a value type on line %d\n", Line);
            match_lparen();
            match_rparen();
            return make_typed_leaf(A_INTLIT, storage_size(type), TYPE_I64);
        }
        if (local_enum < 0 && !strcmp(ModulePrefix, "std__unsafe__mem") &&
            (!strcmp(name, "__runtime_memmove") || !strcmp(name, "__runtime_memzero")))
        {
            if (!UnsafeDepth)
                fatalf("runtime memory access requires unsafe\n");
            int move = !strcmp(name, "__runtime_memmove");
            match_lparen();
            ast_node *args = args_until(T_RPAREN);
            if (argument_count(args) != (move ? 3 : 2))
                fatalf("invalid runtime memory argument count\n");
            match_rparen();
            return make_typed_node(A_SYSCALL, args, NULL, NULL, move ? RUNTIME_MEMMOVE : RUNTIME_MEMZERO,
                                   pointer_to(TYPE_U8));
        }
        int runtime_io = local_enum < 0 && !strcmp(ModulePrefix, "std__io") &&
                         (!strcmp(name, "__runtime_read") || !strcmp(name, "__runtime_write") || !strcmp(name, "__runtime_exit"));
        if (runtime_io)
        {
            if (!UnsafeDepth)
                fatalf("runtime I/O requires unsafe\n");
            int operation = !strcmp(name, "__runtime_exit") ? RUNTIME_IO_EXIT :
                            !strcmp(name, "__runtime_read") ? RUNTIME_IO_READ : RUNTIME_IO_WRITE;
            match(T_LPAREN, "(");
            ast_node *args = args_until(T_RPAREN);
            if (argument_count(args) != (operation == RUNTIME_IO_EXIT ? 1 : 3))
                fatalf("invalid runtime I/O argument count\n");
            match(T_RPAREN, ")");
            return make_typed_node(A_SYSCALL, args, NULL, NULL, operation, TYPE_I64);
        }
        if (Token.token == T_SCOPE && local_enum >= 0 &&
            (Gsym[local_enum].stype == S_ENUM || Gsym[local_enum].stype == S_UNION))
        {
            reference_symbol(local_enum, name_span);
            return Gsym[local_enum].stype == S_ENUM ? enum_member(local_enum) : union_member(local_enum);
        }
        if (!strcmp(name, "alloc") && (Token.token == T_LPAREN || (Token.token == T_LT && local_enum < 0)))
        {
            if (!UnsafeDepth)
                fatalf("alloc requires unsafe on line %d\n", Line);
            int element = TYPE_U8;
            if (Token.token == T_LT)
                parse_type_arguments(&element, 1);
            if (element == TYPE_VOID)
                fatalf("alloc element type cannot be void on line %d\n", Line);
            match(T_LPAREN, "(");
            ast_node *size = binexpr(0);
            if (!is_integer(size->type))
                fatalf("alloc expects an integer byte or element count\n");
            match(T_RPAREN, ")");
            return make_typed_node(A_ALLOC, size, NULL, NULL, storage_size(element), pointer_to(element));
        }
        if (Token.token == T_SCOPE)
        {
            scan(&Token);
            if (Token.token != T_IDENT)
                fatalf("function name expected after :: on line %d\n", Line);
            name_span.end = Token.span.end;
            id = resolve_qualified(name, Text, name_span);
            scan(&Token);
            if (Token.token == T_LPAREN)
                id = callable_symbol(id);
            reference_symbol(id, name_span);
            if (Gsym[id].stype == S_STRUCT && generic_parameter_count(id))
                id = parse_generic_instance(id);
            if (Gsym[id].stype == S_ENUM && Token.token == T_SCOPE)
                return enum_member(id);
            if (Gsym[id].stype == S_UNION && Token.token == T_SCOPE)
                return union_member(id);
            if (Gsym[id].stype == S_STRUCT && Token.token == T_LBRACE)
                return struct_literal(id);
            if (Gsym[id].stype != S_FUNC)
                fatalf("qualified function expected on line %d\n", Line);
            if (Token.token == T_LPAREN || Gsym[id].type_params)
                return funccall(id);
            return make_typed_leaf(A_FUNREF, id,
                                   function_type(Gsym[id].param_types, Gsym[id].nparams,
                                                 Gsym[id].type, Gsym[id].unsafe_fn));
        }
        id = resolve_name(name);
        if (id < 0)
        {
            diagnostic_at(name_span);
            fatalf("unknown symbol %s on line %d\n", name, Line);
        }
        if (Token.token == T_LPAREN)
            id = callable_symbol(id);
        reference_symbol(id, name_span);
        if (Gsym[id].stype == S_STRUCT && generic_parameter_count(id))
            id = parse_generic_instance(id);
        if (Gsym[id].stype == S_STRUCT && Token.token == T_LBRACE)
            return struct_literal(id);
        if (Gsym[id].type_params)
            return funccall(id);
        if (Token.token == T_LPAREN)
        {
            if (Gsym[id].stype == S_FUNC)
                return funccall(id);
            if (Gsym[id].stype == S_VAR && is_function_type(Gsym[id].type))
                return valuecall(make_typed_leaf(A_IDENT, id, Gsym[id].type));
            fatalf("%s is not a function\n", Gsym[id].name);
        }
        if (Gsym[id].stype == S_FUNC)
            return make_typed_leaf(A_FUNREF, id,
                                   function_type(Gsym[id].param_types, Gsym[id].nparams,
                                                 Gsym[id].type, Gsym[id].unsafe_fn));
        if (Gsym[id].stype != S_VAR)
            fatalf("%s is not a value\n", Gsym[id].name);
        return make_typed_leaf(A_IDENT, id, Gsym[id].type);
    }
    if (Token.token == T_LPAREN)
    {
        scan(&Token);
        n = binexpr(0);
        match(T_RPAREN, ")");
        return n;
    }
    fatalf("expression expected on line %d\n", Line);
}

ast_node *postfix(void)
{
    ast_node *n = primary();
    while (Token.token == T_LBRACK || Token.token == T_DOT || Token.token == T_LPAREN)
    {
        if (Token.token == T_LPAREN)
        {
            n = valuecall(n);
            continue;
        }
        if (Token.token == T_DOT)
        {
            scan(&Token);
            if (Token.token != T_IDENT)
                fatalf("member name expected on line %d\n", Line);
            char member[TEXTLEN + 1];
            strcpy(member, Text);
            source_span member_span = Token.span;
            scan(&Token);
            if (Token.token == T_LPAREN && (!is_union(n->type) || !strcmp(member, "to_string")))
            {
                n = member_call(n, member, member_span);
                continue;
            }
            if (is_union(n->type))
            {
                int id = n->type - TYPE_UNION_BASE;
                if (!strcmp(member, "tag"))
                    n = make_typed_node(A_UNIONTAG, n, NULL, NULL, 0, TYPE_I64);
                else if (!strncmp(member, "is_", 3))
                {
                    int variant = union_variant(id, member + 3);
                    if (variant < 0)
                        fatalf("unknown union variant %s on line %d\n", member + 3, Line);
                    n = make_typed_node(A_UNIONHAS, n, NULL, NULL, variant, TYPE_BOOL);
                }
                else
                {
                    int variant = union_variant(id, member);
                    if (variant < 0 || union_variant_type(id, variant) == TYPE_VOID)
                        fatalf("unknown union payload %s on line %d\n", member, Line);
                    n = make_typed_node(A_UNIONGET, n, NULL, NULL, variant, union_variant_type(id, variant));
                }
                continue;
            }
            if (is_interface(n->type))
                fatalf("interface method call expected on line %d\n", Line);
            int base_type = is_pointer(n->type) ? value_at(n->type) : n->type;
            if (base_type < TYPE_STRUCT_BASE || base_type >= TYPE_STRUCT_POINTER_BASE)
                fatalf("field access needs a struct on line %d\n", Line);
            int id = base_type - TYPE_STRUCT_BASE;
            int field = find_field(id, member);
            if (field < 0)
                fatalf("unknown field %s on line %d\n", member, Line);
            if (!field_visible(id, field, ModulePrefix))
                fatalf("field %s is private on line %d\n", member, Line);
            reference_field(id, field, member_span);
            n = make_typed_node(A_FIELD, n, NULL, NULL, struct_field_offset(id, field),
                                struct_field_type(id, field));
            continue;
        }
        ast_node *index;
        if (!is_pointer(n->type))
            fatalf("indexing non-pointer on line %d\n", Line);
        if (!UnsafeDepth)
            fatalf("pointer indexing requires unsafe on line %d\n", Line);
        scan(&Token);
        index = binexpr(0);
        match(T_RBRACK, "]");
        if (!type_compatible(TYPE_I64, index->type))
            fatalf("index expects i64, got %s on line %d\n", type_name(index->type), Line);
        int element = value_at(n->type);
        if (element == TYPE_VOID)
            fatalf("cannot index a void pointer on line %d\n", Line);
        ast_node *address = make_typed_node(A_ADD, n, NULL, make_unary(A_SCALE, index, storage_size(element)), 0, n->type);
        n = make_typed_node(A_DEREF, address, NULL, NULL, 0, element);
    }
    return n;
}

ast_node *prefix(void)
{
    ast_node *n;
    if (Token.token == T_AMPER)
    {
        scan(&Token);
        n = postfix();
        if (n->type >= TYPE_STRUCT_BASE && n->type < TYPE_STRUCT_POINTER_BASE)
            return make_typed_node(A_ADDR, n, NULL, NULL, 0, pointer_to(n->type));
        if (!UnsafeDepth)
            fatalf("address-of requires unsafe on line %d\n", Line);
        if (n->op != A_IDENT && n->op != A_FIELD)
            fatalf("& needs an identifier or struct field\n");
        return make_typed_node(A_ADDR, n, NULL, NULL, 0, pointer_to(n->type));
    }
    if (Token.token == T_STAR)
    {
        scan(&Token);
        n = prefix();
        if (!is_pointer(n->type))
            fatalf("* needs a pointer\n");
        if (n->type < TYPE_STRUCT_POINTER_BASE && !UnsafeDepth)
            fatalf("pointer dereference requires unsafe on line %d\n", Line);
        return make_typed_node(A_DEREF, n, NULL, NULL, 0, value_at(n->type));
    }
    if (Token.token == T_NOT)
    {
        scan(&Token);
        n = prefix();
        if (!is_integer(n->type) && n->type != TYPE_BOOL)
            fatalf("! expects an integer on line %d\n", Line);
        return make_typed_node(A_NOT, n, NULL, NULL, 0, TYPE_BOOL);
    }
    if (Token.token == T_MINUS)
    {
        scan(&Token);
        if (Token.token == T_INTLIT && Token.value == UINT64_C(9223372036854775808))
        {
            scan(&Token);
            return make_typed_leaf(A_INTLIT, INT64_MIN, TYPE_I64);
        }
        n = prefix();
        if (is_float(n->type))
            return make_typed_node(A_FLOATNEG, n, NULL, NULL, 0, n->type);
        if (!is_integer(n->type))
            fatalf("unary - expects a number on line %d\n", Line);
        return make_typed_node(A_SUBTRACT, make_typed_leaf(A_INTLIT, 0, TYPE_I64), NULL, n, 0, n->type);
    }
    return postfix();
}

ast_node *string_comparison(ast_node *left, ast_node *right, int op)
{
    int equals = findglob("std__string__equals");
    if (equals < 0)
        fatalf("string comparison needs std::string::equals\n");
    ast_node *args = make_node(A_GLUE, left, NULL, right, 0);
    ast_node *call = make_typed_node(A_FUNCCALL, args, NULL, NULL, equals, TYPE_I64);
    ast_node *zero = make_typed_leaf(A_INTLIT, 0, TYPE_I64);
    return make_typed_node(op == T_EQ ? A_NE : A_EQ, call, NULL, zero, 0, TYPE_BOOL);
}

ast_node *binexpr(int minprec)
{
    source_pos start = Token.span.start;
    ast_node *left = prefix();
    for (;;)
    {
        int p = precedence(Token.token), op = Token.token;
        if (p <= minprec)
            break;
        scan(&Token);
        ast_node *right = binexpr(p);
        int type = left->type;
        if (op == T_AND || op == T_OR)
        {
            if ((!is_integer(left->type) && left->type != TYPE_BOOL) ||
                (!is_integer(right->type) && right->type != TYPE_BOOL))
                fatalf("logical operators expect integers on line %d\n", Line);
            left = make_typed_node(op == T_AND ? A_AND : A_OR, left, NULL, right, 0, TYPE_BOOL);
            continue;
        }
        if (is_float(left->type) || is_float(right->type))
        {
            if ((!is_integer(left->type) && !is_float(left->type)) ||
                (!is_integer(right->type) && !is_float(right->type)) || op == T_PERCENT)
                fatalf("invalid floating-point operands on line %d\n", Line);
            int arithmetic_type = left->type == TYPE_F64 || right->type == TYPE_F64 ? TYPE_F64 : TYPE_F32;
            left = make_typed_node(A_NUMOP, coerce_interface(left, arithmetic_type), NULL,
                                  coerce_interface(right, arithmetic_type), arithop(op),
                                  op >= T_EQ && op <= T_GE ? TYPE_BOOL : arithmetic_type);
            continue;
        }
        if (is_integer(left->type) && is_integer(right->type) &&
            (left->type == TYPE_U64 || right->type == TYPE_U64))
        {
            if ((op >= T_EQ && op <= T_GE) || op == T_SLASH || op == T_PERCENT)
            {
                left = make_typed_node(A_NUMOP, left, NULL, right, arithop(op),
                                      op >= T_EQ && op <= T_GE ? TYPE_BOOL : TYPE_U64);
                continue;
            }
            type = TYPE_U64;
        }
        else if (is_integer(left->type) && is_integer(right->type) && left->type != right->type)
            type = TYPE_I64;
        if ((op == T_EQ || op == T_NE) && left->type == right->type &&
            left->type >= TYPE_STRUCT_BASE && left->type < TYPE_STRUCT_POINTER_BASE &&
            left->type == TYPE_STRUCT_BASE + findglob("std__string__string"))
        {
            left = string_comparison(left, right, op);
            continue;
        }
        if ((left->type >= TYPE_STRUCT_BASE && !is_pointer(left->type)) ||
            (right->type >= TYPE_STRUCT_BASE && !is_pointer(right->type)) ||
            left->type == TYPE_VOID || right->type == TYPE_VOID)
            fatalf("invalid operands for binary operator on line %d\n", Line);
        if (is_enum(left->type) || is_enum(right->type))
        {
            if (left->type != right->type || (op != T_EQ && op != T_NE))
                fatalf("enum values support only == and != on line %d\n", Line);
        }
        if (is_union(left->type) || is_union(right->type))
            fatalf("union values cannot be used with binary operators on line %d\n", Line);
        if (is_function_type(left->type) || is_function_type(right->type))
        {
            if ((op != T_EQ && op != T_NE) ||
                !(left->type == right->type ||
                  (is_function_type(left->type) && right->type == TYPE_NULL) ||
                  (left->type == TYPE_NULL && is_function_type(right->type))))
                fatalf("invalid function value operation on line %d\n", Line);
        }
        if ((left->type == TYPE_BOOL || right->type == TYPE_BOOL) &&
            (left->type != TYPE_BOOL || right->type != TYPE_BOOL || (op != T_EQ && op != T_NE)))
            fatalf("invalid bool operation on line %d\n", Line);
        if ((left->type == TYPE_NULL || right->type == TYPE_NULL) &&
            ((op != T_EQ && op != T_NE) ||
             !(is_pointer(left->type) || is_pointer(right->type) ||
               is_function_type(left->type) || is_function_type(right->type))))
            fatalf("null can only be compared with a pointer on line %d\n", Line);
        if (is_pointer(left->type) || is_pointer(right->type))
        {
            int pointer_math = (op == T_PLUS || op == T_MINUS) && is_pointer(left->type) &&
                               left->type < TYPE_STRUCT_POINTER_BASE && !is_pointer(right->type);
            int reverse_math = op == T_PLUS && is_pointer(right->type) &&
                               right->type < TYPE_STRUCT_POINTER_BASE && !is_pointer(left->type);
            int pointer_compare = (op == T_EQ || op == T_NE) &&
                (left->type == right->type || (is_pointer(left->type) && right->type == TYPE_NULL) ||
                 (left->type == TYPE_NULL && is_pointer(right->type)));
            if (!pointer_math && !reverse_math && !pointer_compare)
                fatalf("invalid pointer operation on line %d\n", Line);
        }
        if ((is_pointer(left->type) || is_pointer(right->type)) &&
            op != T_EQ && op != T_NE && !UnsafeDepth)
            fatalf("pointer arithmetic requires unsafe on line %d\n", Line);
        if ((op == T_PLUS || op == T_MINUS) && is_pointer(left->type) && !is_pointer(right->type))
            right = make_unary(A_SCALE, right, type_size(value_at(left->type)));
        else if (op == T_PLUS && is_pointer(right->type) && !is_pointer(left->type))
        {
            ast_node *tmp = left;
            left = right;
            right = make_unary(A_SCALE, tmp, type_size(value_at(left->type)));
            type = left->type;
        }
        if (op >= T_EQ && op <= T_GE)
            type = TYPE_BOOL;
        left = make_typed_node(arithop(op), left, NULL, right, 0, type);
    }
    left->span = (source_span){start, ScannerPreviousEnd};
    return left;
}
