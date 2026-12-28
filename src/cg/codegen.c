#include <internal/cg/codegen.h>
#include <string.h>
#include <internal/cg/cg.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static int copy_value(int r, int type)
{
    if (type < TYPE_STRUCT_BASE || type >= TYPE_STRUCT_POINTER_BASE)
        return r;
    int id = type - TYPE_STRUCT_BASE;
    cgclone(r, struct_size(id));
    for (int i = 0; i < struct_field_count(id); i++)
    {
        int field_type = struct_field_type(id, i);
        if (field_type < TYPE_STRUCT_BASE || field_type >= TYPE_STRUCT_POINTER_BASE)
            continue;
        cgspill(r);
        int child = cgfieldload(cgpeek(), struct_field_offset(id, i), field_type);
        child = copy_value(child, field_type);
        r = cgunspill();
        cgdiscard(cgfieldstore(child, cgdup(r), struct_field_offset(id, i), field_type));
    }
    return r;
}
static int push_args(ast_node *n, const int *params, int *position)
{
    if (!n)
        return 0;
    if (n->op == A_GLUE)
    {
        int left = push_args(n->left, params, position);
        return left + push_args(n->right, params, position);
    }
    int r = genAST(n, NOREG, 0);
    if (params)
        r = copy_value(r, params[(*position)++]);
    cgpusharg(r);
    return 1;
}
int gen_funccall(ast_node *n)
{
    int saved = cgsave(), position = 0;
    int argc = push_args(n->left, Gsym[n->v.id].param_types, &position);
    int r = cgcall(Gsym[n->v.id].name, argc);
    cgrestore(saved);
    return r;
}
static int push_value_args(ast_node *n, int type)
{
    int params[MAX_PARAMS], position = 0;
    for (int i = 0; i < function_param_count(type); i++)
        params[i] = function_param_type(type, i);
    return push_args(n, params, &position);
}
static int gen_valuecall(ast_node *n)
{
    int saved = cgsave();
    cgpusharg(genAST(n->left, NOREG, 0));
    int argc = push_value_args(n->right, n->v.id);
    int r = cgcallindirect(argc);
    cgrestore(saved);
    return r;
}

static int format_string(int value, int type)
{
    int string_type = TYPE_STRUCT_BASE + findglob("std__string__string");
    if (type == string_type)
        return value;
    if (type == TYPE_NULL)
    {
        cgdiscard(value);
        return cgstring("null", 4);
    }
    if (is_interface(type))
    {
        int iface = type - TYPE_INTERFACE_BASE;
        int method = interface_method(iface, "to_string");
        if (method >= 0 && !interface_method_param_count(iface, method) &&
            interface_method_result(iface, method) == string_type)
        {
            cgpusharg(cgfieldload(cgdup(value), 8 * (method + 1), TYPE_I64));
            cgpusharg(cgfieldload(value, 0, TYPE_I64));
            return cgcallindirect(1);
        }
    }
    cgpusharg(value);
    if (is_float(type))
    {
        cgpusharg(cgloadint(type));
        return cgcall("kyoto_format_float", 2);
    }
    if (type == TYPE_U64)
        return cgcall("std__string__from_u64", 1);
    if (is_integer(type))
        return cgcall("std__string__from_i64", 1);
    if (type == TYPE_BOOL)
        return cgcall("std__string____from_bool", 1);

    int base = is_pointer(type) ? value_at(type) : type;
    const char *name = base >= TYPE_STRUCT_BASE && base < TYPE_STRUCT_BASE + NSYMBOLS ?
        struct_display_name(base - TYPE_STRUCT_BASE) : type_name(type);
    cgpusharg(cgstring((char *)name, strlen(name)));
    return cgcall("kyoto_describe", 2);
}

static struct { int type, method; } string_thunks[NSYMBOLS];
static int string_thunk_count;

static void string_thunk_name(int type, int method, char *name, size_t size)
{
    int i = 0;
    for (; i < string_thunk_count; i++)
        if (string_thunks[i].type == type && string_thunks[i].method == method)
            break;
    if (i == string_thunk_count)
    {
        if (i == NSYMBOLS)
            fatalf("too many stringable implementations\n");
        string_thunks[i].type = type;
        string_thunks[i].method = method;
        string_thunk_count++;
    }
    snprintf(name, size, "__kyoto$stringable_%d", i);
}

static int gen_stringablebox(ast_node *n)
{
    int type = n->left->type, method = n->v.id;
    int receiver = genAST(n->left, NOREG, 0);
    if (method >= 0)
        receiver = copy_value(receiver, type);
    cgspill(receiver);
    int box = cgalloc(cgloadint(16), 1);
    cgdiscard(cgfieldstore(cgunspill(), cgdup(box), 0, TYPE_I64));
    char thunk[40], *target = thunk;
    if (method >= 0 && Gsym[method].method_pointer)
        target = Gsym[method].name;
    else
        string_thunk_name(type, method, thunk, sizeof(thunk));
    cgdiscard(cgfieldstore(cgloadfuncaddress(target), cgdup(box), 8, TYPE_I64));
    return box;
}

static void gen_string_thunks(void)
{
    int result_type = TYPE_STRUCT_BASE + findglob("std__string__string");
    for (int i = 0; i < string_thunk_count; i++)
    {
        char name[40];
        snprintf(name, sizeof(name), "__kyoto$stringable_%d", i);
        int value = cgthunkpreamble(name, "stringable.to_string");
        int method = string_thunks[i].method;
        if (method >= 0)
        {
            cgpusharg(copy_value(value, Gsym[method].param_types[0]));
            value = cgcall(Gsym[method].name, 1);
        }
        else
            value = format_string(value, string_thunks[i].type);
        int done = next_label();
        cgreturn(value, done, result_type);
        cglabel(done);
        cgfuncpostamble(result_type);
    }
}

static int gen_interfacebox(ast_node *n)
{
    int id = n->v.id;
    int actual = n->left->type;
    int concrete = actual >= TYPE_STRUCT_POINTER_BASE ? actual - TYPE_STRUCT_POINTER_BASE : actual - TYPE_STRUCT_BASE;
    int receiver = genAST(n->left, NOREG, 0);
    if (actual < TYPE_STRUCT_POINTER_BASE)
        receiver = copy_value(receiver, actual);
    cgspill(receiver);
    int box = cgalloc(cgloadint(8 * (interface_method_count(id) + 1)), 1);
    int value = cgunspill();
    cgdiscard(cgfieldstore(value, cgdup(box), 0, TYPE_I64));
    for (int i = 0; i < interface_method_count(id); i++)
    {
        int method = interface_implementation(id, i, concrete);
        int address = cgloadfuncaddress(Gsym[method].name);
        cgdiscard(cgfieldstore(address, cgdup(box), 8 * (i + 1), TYPE_I64));
    }
    return box;
}
static int gen_interfacecall(ast_node *n)
{
    int saved = cgsave(), position = 0;
    int box = genAST(n->left, NOREG, 0);
    cgpusharg(cgfieldload(cgdup(box), 8 * (n->v.id + 1), TYPE_I64));
    cgpusharg(cgfieldload(box, 0, TYPE_I64));
    int iface = n->left->type - TYPE_INTERFACE_BASE, params[MAX_PARAMS - 1];
    for (int i = 0; i < interface_method_param_count(iface, n->v.id); i++)
        params[i] = interface_method_param_type(iface, n->v.id, i);
    int argc = 1 + push_args(n->right, params, &position);
    int result = cgcallindirect(argc);
    cgrestore(saved);
    return result;
}
static void gen_queued_call(ast_node *call, const char *runtime)
{
    int argc, position = 0;
    if (call->op == A_FUNCCALL)
    {
        cgpusharg(cgloadfuncaddress(Gsym[call->v.id].name));
        argc = push_args(call->left, Gsym[call->v.id].param_types, &position);
    }
    else if (call->op == A_CALLVALUE)
    {
        cgpusharg(genAST(call->left, NOREG, 0));
        argc = push_value_args(call->right, call->v.id);
    }
    else
    {
        int box = genAST(call->left, NOREG, 0);
        cgpusharg(cgfieldload(cgdup(box), 8 * (call->v.id + 1), TYPE_I64));
        cgpusharg(cgfieldload(box, 0, TYPE_I64));
        int iface = call->left->type - TYPE_INTERFACE_BASE, method = call->v.id, params[MAX_PARAMS - 1];
        for (int i = 0; i < interface_method_param_count(iface, method); i++)
            params[i] = interface_method_param_type(iface, method, i);
        argc = 1 + push_args(call->right, params, &position);
    }
    cgqueuecall(argc, runtime);
}
static int gen_syscall(ast_node *n)
{
    static char *const runtime_functions[] = {
        [RUNTIME_IO_READ] = "kyoto_io_read",
        [RUNTIME_IO_WRITE] = "kyoto_io_write",
        [RUNTIME_IO_EXIT] = "kyoto_io_exit",
        [RUNTIME_MEMMOVE] = "kyoto_memmove",
        [RUNTIME_MEMZERO] = "kyoto_memzero",
        [RUNTIME_ATOMIC_LOAD] = "kyoto_atomic_load",
        [RUNTIME_ATOMIC_STORE] = "kyoto_atomic_store",
        [RUNTIME_ATOMIC_EXCHANGE] = "kyoto_atomic_exchange",
        [RUNTIME_ATOMIC_COMPARE_EXCHANGE] = "kyoto_atomic_compare_exchange",
        [RUNTIME_ATOMIC_FETCH_ADD] = "kyoto_atomic_fetch_add",
        [RUNTIME_PARK_UNTIL] = "kyoto_park_until",
        [RUNTIME_WAKE_VALUE] = "kyoto_wake_value",
    };
    int saved = cgsave(), position = 0;
    int argc = push_args(n->left, NULL, &position);
    int r = n->v.id ? cgcall(runtime_functions[n->v.id], argc) : cgsyscall(argc);
    cgrestore(saved);
    return r;
}
static int condition(ast_node *n, int label)
{
    int r = genAST(n, NOREG, 0);
    if (is_float(n->type))
    {
        cgpusharg(r);
        cgpusharg(cgloadint(0));
        cgpusharg(cgloadint(A_NE));
        cgpusharg(cgloadint(n->type));
        r = cgcall("kyoto_numeric_binary", 4);
    }
    if (r != NOREG)
        return cgtest_and_jump(r, label);
    return r;
}
static int break_label, continue_label;
static int logical(ast_node *n)
{
    int branch = next_label(), end = next_label();
    int a = genAST(n->left, NOREG, 0);
    if (n->op == A_AND)
        cgtest_and_jump(a, branch);
    else
        cgtest_and_jump_nonzero(a, branch);
    int b = genAST(n->right, NOREG, 0);
    b = cgnot(b);
    b = cgnot(b);
    cgjump(end);
    cglabel(branch);
    // Only the short-circuit path needs a constant. Reuse the right operand's register.
    cgsetint(b, n->op == A_OR);
    cglabel(end);
    return b;
}

static int gen_initializer(ast_node *value)
{
    int result = genAST(value, NOREG, 0);
    return value->op == A_ZEROSTRUCT ? result : copy_value(result, value->type);
}

static void init_fields(ast_node *n, int base)
{
    if (!n)
        return;
    if (n->op == A_GLUE)
    {
        init_fields(n->left, base);
        init_fields(n->right, base);
        return;
    }
    int value = gen_initializer(n->right);
    int address = base ? cgloadslot(base) : cgpeek();
    cgdiscard(cgfieldstore(value, address, n->v.intvalue, n->type));
}

int genAST(ast_node *n, int reg, int parent)
{
    int a, b;
    if (!n)
        return NOREG;
    switch (n->op)
    {
    case A_GLUE:
        genAST(n->left, NOREG, n->op);
        genfreeregs();
        genAST(n->right, NOREG, n->op);
        genfreeregs();
        return NOREG;
    case A_FUNCTION:
        cgfuncpreamble(Gsym[n->v.id].name, Gsym[n->v.id].size, Gsym[n->v.id].trace_name);
        // Interface dispatch passes a pointer to the boxed receiver. Value
        // methods need a private copy on every invocation.
        if (Gsym[n->v.id].method_owner && !Gsym[n->v.id].method_pointer)
            cginitfield(copy_value(cgloadslot(-8), Gsym[n->v.id].param_types[0]), -8, TYPE_I64);
        genAST(n->left, NOREG, n->op);
        cglabel(Gsym[n->v.id].endlabel);
        cgfuncpostamble(Gsym[n->v.id].type);
        return NOREG;
    case A_INIT:
    case A_ASSIGN:
        b = copy_value(genAST(n->right, NOREG, n->op), n->left->type);
        if (n->left->op == A_LVIDENT)
        {
            if (n->op == A_ASSIGN && n->left->type >= TYPE_STRUCT_BASE && n->left->type < TYPE_STRUCT_POINTER_BASE)
                return cgstorderef(b, cgloadsymbol(n->left->v.id), n->left->type);
            return cgstoresymbol(b, n->left->v.id);
        }
        if (n->left->op == A_FIELD)
        {
            a = genAST(n->left->left, NOREG, n->op);
            if (n->left->type >= TYPE_STRUCT_BASE && n->left->type < TYPE_STRUCT_POINTER_BASE)
                return cgstorderef(b, cgfieldload(a, n->left->v.intvalue, n->left->type), n->left->type);
            return cgfieldstore(b, a, n->left->v.intvalue, n->left->type);
        }
        if (n->left->op == A_DEREF)
        {
            a = genAST(n->left->left, NOREG, n->op);
            return cgstorderef(b, a, n->left->type);
        }
        fatalf("bad assignment target\n");
    case A_SWITCH:
    {
        int previous = break_label;
        break_label = next_label();
        cgdiscard(genAST(n->left, NOREG, A_SWITCH));
        for (ast_node *arm = n->mid; arm; arm = arm->right)
        {
            int skip = next_label();
            condition(arm->left, skip);
            cgdiscard(genAST(arm->mid, NOREG, A_CASE));
            cgjump(break_label);
            cglabel(skip);
        }
        cgdiscard(genAST(n->right, NOREG, A_SWITCH));
        cglabel(break_label);
        break_label = previous;
        return NOREG;
    }
    case A_IF:
        return gen_if_ast(n);
    case A_WHILE:
        return gen_while_ast(n);
    case A_BREAK:
        cgjump(break_label);
        return NOREG;
    case A_CONTINUE:
        cgjump(continue_label);
        return NOREG;
    case A_AND:
    case A_OR:
        return logical(n);
    case A_NOT:
        a = genAST(n->left, NOREG, n->op);
        return cgnot(a);
    case A_RETURN:
        a = n->left ? copy_value(genAST(n->left, NOREG, n->op), n->type) : NOREG;
        cgreturn(a, n->v.intvalue, n->type);
        return NOREG;
    case A_PANIC:
        cgpusharg(genAST(n->left, NOREG, n->op));
        cgdiscard(cgcall("kyoto_panic", 1));
        return NOREG;
    case A_DEFER:
        gen_queued_call(n->left, "kyoto_defer");
        return NOREG;
    case A_SPAWN:
        if (n->left->op == A_RECOVER)
            gen_queued_call(n->left->left, "kyoto_spawn_recover");
        else
            gen_queued_call(n->left, "kyoto_spawn_function");
        return NOREG;
    case A_FUNCCALL:
        return gen_funccall(n);
    case A_FUNREF:
        return cgloadfuncaddress(Gsym[n->v.id].name);
    case A_CALLVALUE:
        return gen_valuecall(n);
    case A_INTERFACEBOX:
        return gen_interfacebox(n);
    case A_STRINGABLEBOX:
        return gen_stringablebox(n);
    case A_TOSTRING:
    {
        int saved = cgsave();
        a = format_string(genAST(n->left, NOREG, n->op), n->left->type);
        cgrestore(saved);
        return a;
    }
    case A_INTERFACECALL:
        return gen_interfacecall(n);
    case A_SYSCALL:
        return gen_syscall(n);
    case A_RECOVER:
    {
        int saved = cgsave();
        int value;
        if (n->left)
        {
            gen_queued_call(n->left, "kyoto_recover");
            value = cgcallresult();
        }
        else
            value = cgcall("kyoto_wait_panic", 0);
        cgrestore(saved);
        return value;
    }
    case A_NUMCAST:
    {
        int saved = cgsave();
        cgpusharg(genAST(n->left, NOREG, n->op));
        cgpusharg(cgloadint(n->left->type));
        cgpusharg(cgloadint(n->type));
        int value = cgcall("kyoto_numeric_cast", 3);
        cgrestore(saved);
        return value;
    }
    case A_NUMOP:
    {
        int saved = cgsave();
        cgpusharg(genAST(n->left, NOREG, n->op));
        cgpusharg(genAST(n->right, NOREG, n->op));
        cgpusharg(cgloadint(n->v.id));
        cgpusharg(cgloadint(is_float(n->left->type) ? n->left->type : TYPE_U64));
        int value = cgcall("kyoto_numeric_binary", 4);
        cgrestore(saved);
        return value;
    }
    case A_FLOATNEG:
        return cgfloatneg(genAST(n->left, NOREG, n->op), n->type);
    case A_INTLIT:
        return cgloadint(n->v.intvalue);
    case A_STRLIT:
        return cgstring(n->svalue, n->v.intvalue);
    case A_STRUCTLIT:
        cgnewstruct(struct_size(n->type - TYPE_STRUCT_BASE), n->v.intvalue);
        init_fields(n->left, n->v.intvalue);
        return cgloadslot(n->v.intvalue);
    case A_ZEROSTRUCT:
        a = cgalloc(cgloadint(struct_size(n->type - TYPE_STRUCT_BASE)), 1);
        cgspill(a);
        init_fields(n->left, 0);
        return cgunspill();
    case A_ALLOC:
        a = genAST(n->left, NOREG, n->op);
        return cgalloc(a, n->v.intvalue);
    case A_UNIONNEW:
        a = n->left ? gen_initializer(n->left) : cgloadint(0);
        return cgunionnew(a, n->v.intvalue);
    case A_UNIONTAG:
        return cguniontag(genAST(n->left, NOREG, n->op));
    case A_UNIONHAS:
        return cgunionhas(genAST(n->left, NOREG, n->op), n->v.intvalue);
    case A_UNIONGET:
        return cgunionget(genAST(n->left, NOREG, n->op), n->v.intvalue);
    case A_FIELD:
        a = genAST(n->left, NOREG, n->op);
        return cgfieldload(a, n->v.intvalue, n->type);
    case A_IDENT:
        return cgloadsymbol(n->v.id);
    case A_ADDR:
        if (n->left->type >= TYPE_STRUCT_BASE && n->left->type < TYPE_STRUCT_POINTER_BASE)
            return genAST(n->left, NOREG, n->op);
        if (n->left->op == A_FIELD)
        {
            a = genAST(n->left->left, NOREG, n->op);
            b = cgloadint(n->left->v.intvalue);
            return cgadd(b, a);
        }
        return cgaddress(n->left->v.id);
    case A_DEREF:
        a = genAST(n->left, NOREG, n->op);
        return n->type >= TYPE_STRUCT_BASE && n->type < TYPE_STRUCT_POINTER_BASE ? a : cgderef(a, n->type);
    case A_SCALE:
        a = genAST(n->left, NOREG, n->op);
        return cgscale(a, n->v.intvalue);
    case A_PRINT:
        a = genAST(n->left, NOREG, n->op);
        genprintint(a);
        return NOREG;
    default:
        break;
    }
    a = genAST(n->left, NOREG, n->op);
    b = genAST(n->right, NOREG, n->op);
    switch (n->op)
    {
    case A_ADD:
        return cgwidth(cgadd(a, b), n->type);
    case A_SUBTRACT:
        return cgwidth(cgsub(a, b), n->type);
    case A_MULTIPLY:
        return cgwidth(cgmul(a, b), n->type);
    case A_DIVIDE:
        return cgwidth(cgdiv(a, b), n->type);
    case A_MODULO:
        return cgwidth(cgmod(a, b), n->type);
    case A_EQ:
    case A_NE:
    case A_LT:
    case A_LE:
    case A_GT:
    case A_GE:
        return cgcompare_and_set(n->op, a, b);
    default:
        fatalf("unknown AST operator %d\n", n->op);
    }
}
int gen_if_ast(ast_node *n)
{
    int no = next_label(), end = n->right ? next_label() : 0;
    condition(n->left, no);
    cgdiscard(genAST(n->mid, NOREG, A_IF));
    if (n->right)
        cgjump(end);
    cglabel(no);
    if (n->right)
    {
        cgdiscard(genAST(n->right, NOREG, A_IF));
        cglabel(end);
    }
    return NOREG;
}
int gen_while_ast(ast_node *n)
{
    int start = next_label(), end = next_label(), step = n->mid ? next_label() : start;
    int old_break = break_label, old_continue = continue_label;
    break_label = end;
    continue_label = step;
    cglabel(start);
    cgpoll();
    condition(n->left, end);
    cgdiscard(genAST(n->right, NOREG, A_WHILE));
    if (n->mid)
    {
        cglabel(step);
        cgdiscard(genAST(n->mid, NOREG, A_WHILE));
    }
    cgjump(start);
    cglabel(end);
    break_label = old_break;
    continue_label = old_continue;
    return NOREG;
}
void genpreamble(const char *entry) { cgpreamble(entry); }
void gen_test_entry(const int *tests, int count)
{
    cgfuncpreamble("__kyoto_test_entry", 8, "__kyoto_test_entry");
    int selection = cgcall("kyoto_test_index", 0);
    cgdiscard(cgfieldstore(selection, cgstackaddr(-8), 0, TYPE_I64));
    int done = next_label();
    for (int i = 0; i < count; i++)
    {
        int skip = next_label(), id = tests[i], receiver = Gsym[id].method_owner;
        int index = cgfieldload(cgstackaddr(-8), 0, TYPE_I64);
        cgcompare_and_jump(A_EQ, index, cgloadint(i + 1), skip);
        if (receiver)
            cgpusharg(genAST(make_zero_value(TYPE_STRUCT_BASE + receiver - 1), NOREG, 0));
        int status = cgcall(Gsym[id].name, receiver != 0);
        if (Gsym[id].type != TYPE_VOID)
        {
            cgpusharg(status);
            cgpusharg(cgloadint(Gsym[id].type == TYPE_BOOL));
            status = cgcall("kyoto_test_result", 2);
        }
        cgreturn(status, done, TYPE_I64);
        cgdiscard(status);
        cglabel(skip);
    }
    int invalid = cgloadint(2);
    cgreturn(invalid, done, TYPE_I64);
    cglabel(done);
    cgfuncpostamble(TYPE_I64);
}

void genpostamble(void)
{
    gen_string_thunks();
    cgpostamble();
}
void genfreeregs(void) { freeall_registers(); }
void genprintint(int r) { cgprintint(r); }
