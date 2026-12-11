#include <internal/cg/codegen.h>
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
static int push_args(ast_node *n, int function, int *position)
{
    if (!n)
        return 0;
    if (n->op == A_GLUE)
        return push_args(n->left, function, position) + push_args(n->right, function, position);
    int r = genAST(n, NOREG, 0);
    if (function >= 0)
        r = copy_value(r, Gsym[function].param_types[(*position)++]);
    cgpusharg(r);
    return 1;
}
int gen_funccall(ast_node *n)
{
    int saved = cgsave(), position = 0;
    int argc = push_args(n->left, n->v.id, &position);
    int r = cgcall(Gsym[n->v.id].name, argc);
    cgrestore(saved);
    return r;
}
static int push_value_args(ast_node *n, int type, int *position)
{
    if (!n)
        return 0;
    if (n->op == A_GLUE)
        return push_value_args(n->left, type, position) + push_value_args(n->right, type, position);
    int r = copy_value(genAST(n, NOREG, 0), function_param_type(type, (*position)++));
    cgpusharg(r);
    return 1;
}
static int gen_valuecall(ast_node *n)
{
    int saved = cgsave(), position = 0;
    cgpusharg(genAST(n->left, NOREG, 0));
    int argc = push_value_args(n->right, n->v.id, &position);
    int r = cgcallindirect(argc);
    cgrestore(saved);
    return r;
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
    int box = cgalloc(cgloadint(8 * (interface_method_count(id) + 1)));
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
    int argc = 1 + push_args(n->right, -1, &position);
    int result = cgcallindirect(argc);
    cgrestore(saved);
    return result;
}
static int gen_syscall(ast_node *n)
{
    int saved = cgsave(), position = 0;
    int argc = push_args(n->left, -1, &position);
    int r = n->v.id ? cgcall(n->v.id == 1 ? "kyoto_io_write" : "kyoto_io_exit", argc) : cgsyscall(argc);
    cgrestore(saved);
    return r;
}
static int condition(ast_node *n, int label)
{
    int r = genAST(n, NOREG, 0);
    if (r != NOREG)
        return cgtest_and_jump(r, label);
    return r;
}
static int break_label, continue_label;
static int logical(ast_node *n)
{
    int branch = next_label(), end = next_label();
    int result = cgloadint(n->op == A_AND ? 0 : 1);
    int a = genAST(n->left, NOREG, 0);
    if (n->op == A_AND)
        cgtest_and_jump(a, branch);
    else
        cgtest_and_jump_nonzero(a, branch);
    int b = genAST(n->right, NOREG, 0);
    b = cgnot(b);
    b = cgnot(b);
    cgmove(result, b);
    cgjump(end);
    cglabel(branch);
    cglabel(end);
    return result;
}

static void init_fields(ast_node *n, int base)
{
    if (n->op == A_GLUE)
    {
        init_fields(n->left, base);
        init_fields(n->right, base);
        return;
    }
    int value = copy_value(genAST(n->right, NOREG, 0), n->type);
    int address = cgloadslot(base);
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
        cgfuncpreamble(Gsym[n->v.id].name, Gsym[n->v.id].size);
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
        if (n->left->op == A_ARRAYINDEX)
        {
            a = genAST(n->left->left, NOREG, n->op);
            int index = genAST(n->left->right, NOREG, n->op);
            return cgfieldstore(b, cgarrayaddress(a, index), 0, n->left->type);
        }
        fatalf("bad assignment target\n");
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
    case A_FUNCCALL:
        return gen_funccall(n);
    case A_FUNREF:
        return cgloadfuncaddress(Gsym[n->v.id].name);
    case A_CALLVALUE:
        return gen_valuecall(n);
    case A_INTERFACEBOX:
        return gen_interfacebox(n);
    case A_INTERFACECALL:
        return gen_interfacecall(n);
    case A_SYSCALL:
        return gen_syscall(n);
    case A_INTLIT:
        return cgloadint(n->v.intvalue);
    case A_STRLIT:
        return cgstring(n->svalue, n->v.intvalue);
    case A_STRUCTLIT:
        cgnewstruct(struct_size(n->type - TYPE_STRUCT_BASE), n->v.intvalue);
        if (n->left)
            init_fields(n->left, n->v.intvalue);
        return cgloadslot(n->v.intvalue);
    case A_ALLOC:
        a = genAST(n->left, NOREG, n->op);
        return cgalloc(a);
    case A_ARRAYNEW:
        return cgarraynew(genAST(n->left, NOREG, n->op));
    case A_ARRAYLEN:
        return cgarraylen(genAST(n->left, NOREG, n->op));
    case A_ARRAYINDEX:
        a = genAST(n->left, NOREG, n->op);
        b = genAST(n->right, NOREG, n->op);
        return cgderef(cgarrayaddress(a, b), n->type);
    case A_UNIONNEW:
        a = n->left ? copy_value(genAST(n->left, NOREG, n->op), n->left->type) : cgloadint(0);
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
        return cgaddress(n->left->v.id);
    case A_DEREF:
        a = genAST(n->left, NOREG, n->op);
        return n->type >= TYPE_STRUCT_BASE ? a : cgderef(a, n->type);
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
        return cgadd(a, b);
    case A_SUBTRACT:
        return cgsub(a, b);
    case A_MULTIPLY:
        return cgmul(a, b);
    case A_DIVIDE:
        return cgdiv(a, b);
    case A_MODULO:
        return cgmod(a, b);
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
    genAST(n->mid, NOREG, A_IF);
    if (n->right)
        cgjump(end);
    cglabel(no);
    if (n->right)
    {
        genAST(n->right, NOREG, A_IF);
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
    condition(n->left, end);
    genAST(n->right, NOREG, A_WHILE);
    if (n->mid)
    {
        cglabel(step);
        genAST(n->mid, NOREG, A_WHILE);
    }
    cgjump(start);
    cglabel(end);
    break_label = old_break;
    continue_label = old_continue;
    return NOREG;
}
void genpreamble(void) { cgpreamble(); }
void genpostamble(void) { cgpostamble(); }
void genfreeregs(void) { freeall_registers(); }
void genprintint(int r) { cgprintint(r); }
