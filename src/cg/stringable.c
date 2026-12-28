#include <internal/cg/codegen.h>
#include <string.h>
#include <internal/cg/cg.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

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

int format_string(int value, int type)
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
    if (is_builtin_sum(type))
    {
        char thunk[40];
        string_thunk_name(type, -1, thunk, sizeof(thunk));
        cgpusharg(value);
        return cgcall(thunk, 1);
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

int gen_stringablebox(ast_node *n)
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

// A conversion thunk takes a single receiver saved in slot -8. Reusing
// thunks for nested results avoids generating both payloads at the call site.
static int format_variant(int id, int tag)
{
    const char *label = union_variant_name(id, tag);
    int payload = union_variant_type(id, tag);
    if (payload == TYPE_VOID)
        return cgstring((char *)label, strlen(label));

    char prefix[TEXTLEN + 2];
    int length = snprintf(prefix, sizeof(prefix), "%s(", label);
    if (length < 0 || length >= (int)sizeof(prefix))
        fatalf("variant name too long\n");
    cgpusharg(cgstring(prefix, length));
    int value = cgunionget(cgloadslot(-8), tag);
    int method = find_string_override(payload);
    if (method >= 0)
    {
        cgpusharg(copy_value(value, Gsym[method].param_types[0]));
        value = cgcall(Gsym[method].name, 1);
    }
    else
        value = format_string(value, payload);
    cgpusharg(value);
    cgpusharg(cgcall("std__string__concat", 2));
    cgpusharg(cgstring(")", 1));
    return cgcall("std__string__concat", 2);
}

void gen_string_thunks(void)
{
    int result_type = TYPE_STRUCT_BASE + findglob("std__string__string");
    for (int i = 0; i < string_thunk_count; i++)
    {
        char name[40];
        snprintf(name, sizeof(name), "__kyoto$stringable_%d", i);
        int value = cgthunkpreamble(name, "stringable.to_string");
        int method = string_thunks[i].method;
        int type = string_thunks[i].type;
        int done = next_label();
        if (is_builtin_sum(type))
        {
            int id = type - TYPE_UNION_BASE, second = next_label();
            cgtest_and_jump(cgunionhas(value, 0), second);
            cgreturn(format_variant(id, 0), done, result_type);
            cglabel(second);
            value = format_variant(id, 1);
        }
        else if (method >= 0)
        {
            cgpusharg(copy_value(value, Gsym[method].param_types[0]));
            value = cgcall(Gsym[method].name, 1);
        }
        else
            value = format_string(value, type);
        cgreturn(value, done, result_type);
        cglabel(done);
        cgfuncpostamble(result_type);
    }
}
