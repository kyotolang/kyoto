#include <internal/parser/statement.h>
#include <internal/parser/parser.h>
#include <string.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

void parse_type_arguments(int *args, int count)
{
    match(T_LT, "type arguments beginning with <");
    for (int i = 0; i < count; i++)
    {
        args[i] = parse_type();
        if (i + 1 < count)
            match(T_COMMA, ",");
    }
    match(T_GT, ">");
}

int builtin_union(const char *name)
{
    if (!strcmp(name, "result"))
        return findglob("$result");
    if (!strcmp(name, "option"))
        return findglob("$option");
    return -1;
}

int parse_generic_instance(int id)
{
    int args[4], count = generic_parameter_count(id);
    parse_type_arguments(args, count);
    for (int i = 0; i < count; i++)
        if (args[i] == TYPE_VOID)
            fatalf("void generic argument on line %d\n", Line);
    return instantiate_struct(id, args, count);
}

int parse_type(void)
{
    int type, pointers = 0;
    while (Token.token == T_STAR)
    {
        pointers++;
        scan(&Token);
    }
    if (Token.token == T_FUNCTION || Token.token == T_UNSAFE)
    {
        int unsafe_fn = Token.token == T_UNSAFE;
        if (unsafe_fn)
            scan(&Token);
        match(T_FUNCTION, "function");
        match(T_LPAREN, "(");
        int params[MAX_PARAMS], count = 0;
        while (Token.token != T_RPAREN)
        {
            if (count == MAX_PARAMS)
                fatalf("at most 32 function parameters are supported\n");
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
        type = function_type(params, count, result, unsafe_fn);
    }
    else if (Token.token == T_IDENT)
    {
        char name[TEXTLEN + 1];
        strcpy(name, Text);
        source_span name_span = Token.span;
        scan(&Token);
        int id, parameter = resolve_generic_parameter(name);
        if (parameter >= 0)
        {
            type = parameter;
            goto type_suffix;
        }
        if (Token.token == T_LT && builtin_union(name) >= 0)
            id = builtin_union(name);
        else if (Token.token == T_SCOPE)
        {
            scan(&Token);
            if (Token.token != T_IDENT)
                fatalf("type name expected after ::\n");
            name_span.end = Token.span.end;
            id = resolve_qualified(name, Text, name_span);
            scan(&Token);
        }
        else
            id = resolve_name(name);
        if (id < 0 || (Gsym[id].stype != S_STRUCT && Gsym[id].stype != S_ENUM && Gsym[id].stype != S_UNION && Gsym[id].stype != S_INTERFACE))
        {
            diagnostic_at(name_span);
            fatalf("unknown type %s on line %d\n", name, Line);
        }
        reference_symbol(id, name_span);
        if (generic_parameter_count(id))
            id = parse_generic_instance(id);
        type = (Gsym[id].stype == S_ENUM ? TYPE_ENUM_BASE :
                Gsym[id].stype == S_UNION ? TYPE_UNION_BASE :
                Gsym[id].stype == S_INTERFACE ? TYPE_INTERFACE_BASE : TYPE_STRUCT_BASE) + id;
    }
    else
    {
        switch (Token.token)
        {
        case T_VOID:
            type = TYPE_VOID;
            break;
        case T_U8:
            type = TYPE_U8;
            break;
        case T_I32:
            type = TYPE_I32;
            break;
        case T_I64:
            type = TYPE_I64;
            break;
        case T_I8: type = TYPE_I8; break;
        case T_I16: type = TYPE_I16; break;
        case T_U16: type = TYPE_U16; break;
        case T_U32: type = TYPE_U32; break;
        case T_U64: type = TYPE_U64; break;
        case T_F32: type = TYPE_F32; break;
        case T_F64: type = TYPE_F64; break;
        case T_BOOL:
            type = TYPE_BOOL;
            break;
        default:
            fatalf("type expected on line %d\n", Line);
        }
        scan(&Token);
    }
type_suffix:
    while (Token.token == T_STAR)
    {
        pointers++;
        scan(&Token);
    }
    while (pointers--)
        type = pointer_to(type);
    return type;
}
int new_local_offset(int type)
{
    (void)type;
    LocalOffset += 8;
    return -LocalOffset;
}
static int parse_method_receiver(generic_method_scope *scope, int specialization, int *owner)
{
    int generic = Token.token == T_IDENT ? resolve_name(Text) : -1;
    if (generic < 0 || Gsym[generic].stype != S_STRUCT || !generic_parameter_count(generic))
        return parse_type();

    reference_symbol(generic, Token.span);
    scan(&Token);
    match(T_LT, "<");
    scope->count = generic_parameter_count(generic);
    if (specialization >= 0)
        generic_struct_arguments(specialization, scope->types);
    for (int i = 0; i < scope->count; i++)
    {
        if (Token.token != T_IDENT)
            fatalf("receiver type parameter expected on line %d\n", Line);
        for (int j = 0; j < i; j++)
            if (!strcmp(scope->names[j], Text))
                fatalf("duplicate receiver type parameter %s on line %d\n", Text, Line);
        strcpy(scope->names[i], Text);
        if (specialization < 0)
            scope->types[i] = TYPE_PARAM_BASE + i;
        scan(&Token);
        if (i + 1 < scope->count)
            match(T_COMMA, ",");
    }
    match(T_GT, ">");
    *owner = specialization < 0 ? generic : specialization;
    return TYPE_STRUCT_BASE + instantiate_struct(generic, scope->types, scope->count);
}

int parse_constraint(void)
{
    if (Token.token != T_COLON)
        return CONSTRAINT_NONE;
    scan(&Token);
    if (Token.token != T_IDENT || (strcmp(Text, "stringable") && strcmp(Text, "comparable")))
        fatalf("expected stringable or comparable constraint on line %d\n", Line);
    int constraint = !strcmp(Text, "comparable") ? CONSTRAINT_COMPARABLE : CONSTRAINT_STRINGABLE;
    match_ident();
    return constraint;
}

static void parse_function_type_parameters(generic_method_scope *scope, const int *args)
{
    match(T_LT, "<");
    for (;;)
    {
        int i = scope->count;
        if (i == 4)
            fatalf("at most four generic parameters are supported\n");
        match_ident();
        for (int j = 0; j < i; j++)
            if (!strcmp(scope->names[j], Text))
                fatalf("duplicate generic parameter %s on line %d\n", Text, Line);
        strcpy(scope->names[i], Text);
        scope->types[i] = args ? args[i] : TYPE_PARAM_BASE + i;
        int constraint = parse_constraint();
        if (args)
            check_constraint(constraint, args[i]);
        scope->count++;
        if (Token.token != T_COMMA)
            break;
        scan(&Token);
    }
    match(T_GT, ">");
}

static int breaks_loop(ast_node *node)
{
    if (!node || node->op == A_WHILE || node->op == A_SWITCH)
        return 0;
    return node->op == A_BREAK || breaks_loop(node->left) || breaks_loop(node->mid) || breaks_loop(node->right);
}

static int terminates(ast_node *node)
{
    if (!node)
        return 0;
    switch (node->op)
    {
    case A_RETURN:
    case A_PANIC:
        return 1;
    case A_GLUE:
        return terminates(node->left) || terminates(node->right);
    case A_SWITCH:
    {
        if (!node->v.intvalue)
            return 0;
        for (ast_node *arm = node->mid; arm; arm = arm->right)
            if (breaks_loop(arm->mid) || !terminates(arm->mid))
                return 0;
        return !node->right || (!breaks_loop(node->right) && terminates(node->right));
    }
    case A_IF:
        return terminates(node->mid) && terminates(node->right);
    case A_WHILE:
        return node->left->op == A_INTLIT && node->left->v.intvalue && !breaks_loop(node->right);
    default:
        return 0;
    }
}

ast_node *function_declaration(int specialization, const int *type_args, const char *instance_name, int declaration)
{
    function_source source = save_function_source();
    source_model_mark header = source_model_save();
    generic_method_scope scope = {0};
    int id, ret = TYPE_VOID, params = 0;
    int is_private = Token.token == T_PRIVATE;
    if (is_private)
        scan(&Token);
    int is_unsafe = Token.token == T_UNSAFE;
    if (is_unsafe)
        scan(&Token);
    match(T_FUNCTION, "function");
    int receiver_type = 0, receiver_pointer = 0, receiver_struct = -1;
    char receiver_name[TEXTLEN + 1] = "", receiver_label[TEXTLEN + 1] = "";
    source_span receiver_span = {0};
    if (declaration != FUNCTION_LITERAL && Token.token == T_LPAREN)
    {
        scan(&Token);
        receiver_span = Token.span;
        match_ident();
        strcpy(receiver_name, Text);
        match(T_COLON, ":");
        if (Token.token == T_STAR)
        {
            receiver_pointer = 1;
            scan(&Token);
        }
        if (Token.token == T_IDENT)
            strcpy(receiver_label, Text);
        receiver_type = parse_method_receiver(&scope, specialization, &receiver_struct);
        if (receiver_type < TYPE_STRUCT_BASE || receiver_type >= TYPE_STRUCT_POINTER_BASE)
            fatalf("method receiver must be a struct on line %d\n", Line);
        if (receiver_struct < 0)
            receiver_struct = receiver_type - TYPE_STRUCT_BASE;
        if (strcmp(struct_module(receiver_struct), ModulePrefix))
            fatalf("method must be declared in the struct module on line %d\n", Line);
        match(T_RPAREN, ")");
    }
    else if (is_private)
        fatalf("private function needs a receiver on line %d\n", Line);
    source_span name_span = Token.span;
    char full[TEXTLEN + 1], label[TEXTLEN + 1];
    if (declaration == FUNCTION_LITERAL)
    {
        strcpy(label, "anonymous");
    }
    else
    {
        match_ident();
        strcpy(label, Text);
    }
    if (declaration == FUNCTION_LITERAL)
    {
        snprintf(full, sizeof(full), "__kyoto$anonymous_%d", next_label());
    }
    else if (receiver_struct >= 0)
    {
        if (snprintf(full, sizeof(full), "%s__%s__%c", Gsym[receiver_struct].name, Text, receiver_pointer ? 'p' : 'v') >= (int)sizeof(full))
            fatalf("method name too long\n");
        if (declaration < 0 && find_declared_method(receiver_struct, Text, receiver_pointer) >= 0)
            fatalf("duplicate method %s on line %d\n", Text, Line);
        if (declaration < 0 && specialization < 0 && find_declared_method(receiver_struct, Text, !receiver_pointer) >= 0)
            fprintf(stderr, "warning: both value and pointer receivers define %s on line %d\n", Text, Line);
        else if (declaration < 0 && specialization < 0 && has_method_receiver(receiver_struct, !receiver_pointer) &&
                 !has_method_receiver(receiver_struct, receiver_pointer))
            fprintf(stderr, "warning: mixed value and pointer receivers for %s on line %d\n",
                    Gsym[receiver_struct].name, Line);
    }
    else if (instance_name)
        strcpy(full, instance_name);
    else if (ModulePrefix[0])
    {
        if (snprintf(full, sizeof(full), "%s__%s", ModulePrefix, Text) >= sizeof(full))
            fatalf("function name too long\n");
    }
    else
        strcpy(full, Text);
    int factory_type = -1;
    if (declaration != FUNCTION_LITERAL && receiver_struct < 0 && !instance_name)
    {
        int existing = findglob(full);
        if (existing >= 0 && Gsym[existing].stype == S_STRUCT)
        {
            factory_type = existing;
            size_t length = strlen(full);
            if (length + sizeof("$factory") > sizeof(full))
                fatalf("factory name too long\n");
            strcpy(full + length, "$factory");
        }
    }
    if (receiver_struct < 0 && Token.token == T_LT)
    {
        if (!strcmp(full, "main"))
            fatalf("main cannot be generic\n");
        parse_function_type_parameters(&scope, type_args);
    }
    id = declaration;
    if (declaration < 0)
    {
        if (findglob(full) >= 0)
            fatalf("duplicate function %s\n", full);
        id = addglob(full, TYPE_VOID, S_FUNC, 0);
        Gsym[id].unsafe_fn = is_unsafe;
        Gsym[id].trace_name = function_trace_name(label, receiver_struct >= 0 ? receiver_label : NULL, receiver_pointer);
        if (receiver_struct >= 0)
        {
            Gsym[id].method_owner = receiver_struct + 1;
            Gsym[id].method_pointer = receiver_pointer;
            Gsym[id].method_private = is_private;
            Gsym[id].method_name = strdup(label);
        }
        if (scope.count && specialization < 0 && !type_args)
        {
            Gsym[id].generic_template = 1;
            Gsym[id].type_params = receiver_struct < 0 ? scope.count : 0;
            remember_generic_function(id, source);
        }
    }
    const generic_method_scope *previous_scope = declaration == FUNCTION_LITERAL ?
        NULL : set_generic_method_scope(scope.count ? &scope : NULL);
    Functionid = id;
    freeloclsyms();
    if (receiver_struct >= 0)
    {
        int param_type = receiver_pointer ? pointer_to(receiver_type) : receiver_type;
        Gsym[id].param_types[params] = param_type;
        int param_id = addlocl(receiver_name, param_type, S_VAR, C_PARAM, 1, new_local_offset(param_type));
        if (declaration != FUNCTION_SIGNATURE)
            declare_symbol(param_id, receiver_span, receiver_name);
        params++;
    }
    match(T_LPAREN, "(");
    ast_node *default_argument = NULL;
    while (Token.token != T_RPAREN)
    {
        char name[TEXTLEN + 1];
        int type;
        if (params == MAX_PARAMS)
            fatalf("at most 32 parameters are supported\n");
        source_span param_span = Token.span;
        match_ident();
        strcpy(name, Text);
        match(T_COLON, ":");
        type = parse_type();
        Gsym[id].param_types[params] = type;
        int param_id = addlocl(name, type, S_VAR, C_PARAM, 1, new_local_offset(type));
        if (declaration != FUNCTION_SIGNATURE)
            declare_symbol(param_id, param_span, name);
        params++;
        if (Token.token == T_ASSIGN)
        {
            scan(&Token);
            default_argument = binexpr(0);
            if (receiver_struct >= 0 || declaration == FUNCTION_LITERAL || default_argument->op != A_STRLIT ||
                default_argument->type != type || Token.token != T_RPAREN)
                fatalf("only the last parameter of a function can have a string literal default\n");
        }
        if (Token.token != T_COMMA)
            break;
        scan(&Token);
    }
    match(T_RPAREN, ")");
    if (Token.token == T_ARROW)
    {
        scan(&Token);
        ret = parse_type();
    }
    Gsym[id].type = ret;
    Gsym[id].nparams = params;
    if (declaration < 0)
        Gsym[id].default_argument = default_argument;
    if (factory_type >= 0 &&
        (params || scope.count || generic_parameter_count(factory_type) ||
         ret != pointer_to(TYPE_STRUCT_BASE + factory_type)))
    {
        diagnostic_at(name_span);
        fatalf("a same-name factory must take no arguments and return a pointer to its struct\n");
    }
    if (declaration != FUNCTION_LITERAL && !strcmp(label, "new") &&
        (receiver_struct >= 0 || params || !is_pointer(ret) || value_at(ret) == TYPE_VOID))
    {
        diagnostic_at(name_span);
        fatalf("constructor must be declared as function new() -> *type\n");
    }
    if (declaration != FUNCTION_LITERAL && is_pointer(ret) &&
        (!strncmp(label, "new_", 4) || (!strncmp(label, "new", 3) && label[3] >= 'A' && label[3] <= 'Z')))
    {
        diagnostic_at(name_span);
        fatalf("constructor must be named new\n");
    }
    if (receiver_struct >= 0 && !strcmp(label, "to_string") &&
        (is_private || is_unsafe || params != 1 || ret != TYPE_STRUCT_BASE + findglob("std__string__string")))
        fatalf("to_string must be a public, safe method with no arguments returning string\n");
    if (declaration < 0)
    {
        Gsym[id].endlabel = next_label();
        declare_symbol(id, name_span, label);
    }
    else if (CheckMode)
    {
        // The signature already contributed type references to the source model.
        source_model_restore(header);
        for (int local = NSYMBOLS - 1; local > Locls; local--)
            declare_symbol(local, Gsym[local].declaration, Gsym[local].name);
    }
    if (declaration == FUNCTION_SIGNATURE)
    {
        set_generic_method_scope(previous_scope);
        return make_function_node(NULL, id, ret);
    }
    int previous_unsafe = UnsafeDepth;
    UnsafeDepth = is_unsafe;
    int previous_loop = LoopDepth, previous_switch = SwitchDepth;
    LoopDepth = SwitchDepth = 0;
    int diagnostics = DiagnosticCount;
    ast_node *body = compound_statement();
    if (DiagnosticCount == diagnostics && ret != TYPE_VOID && !terminates(body))
    {
        diagnostic_at(name_span);
        fatalf("missing return in %s: expected %s on every path on line %d\n",
               label, type_name(ret), name_span.start.line);
    }
    Gsym[id].size = LocalOffset;
    SwitchDepth = previous_switch;
    finish_function(id, ScannerPreviousEnd.offset);
    UnsafeDepth = previous_unsafe;
    LoopDepth = previous_loop;
    if (declaration != FUNCTION_LITERAL)
        set_generic_method_scope(previous_scope);
    ast_node *tree = make_function_node(body, id, ret);
    tree->span = (source_span){source.first_token.span.start, ScannerPreviousEnd};
    return tree;
}
