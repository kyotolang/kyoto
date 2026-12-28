#include <inttypes.h>
#include <stdio.h>
#include <internal/ast/node.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static const char *const op_names[] = {
    [A_ADD] = "Add", [A_SUBTRACT] = "Subtract", [A_MULTIPLY] = "Multiply",
    [A_DIVIDE] = "Divide", [A_MODULO] = "Modulo",
    [A_EQ] = "Equal", [A_NE] = "NotEqual", [A_LT] = "Less", [A_LE] = "LessEqual",
    [A_GT] = "Greater", [A_GE] = "GreaterEqual",
    [A_INTLIT] = "Integer", [A_IDENT] = "Name", [A_LVIDENT] = "Binding",
    [A_ASSIGN] = "Assign", [A_INIT] = "Initialize", [A_GLUE] = "Sequence",
    [A_IF] = "If", [A_SWITCH] = "Switch", [A_CASE] = "Case", [A_WHILE] = "While", [A_PRINT] = "Print",
    [A_FUNCTION] = "Function", [A_RETURN] = "Return", [A_FUNCCALL] = "Call",
    [A_ADDR] = "AddressOf", [A_DEREF] = "Dereference", [A_SCALE] = "Scale",
    [A_STRLIT] = "String", [A_SYSCALL] = "Syscall", [A_STRUCTLIT] = "StructLiteral",
    [A_FIELDINIT] = "FieldInitializer", [A_FIELD] = "Field",
    [A_ALLOC] = "Allocate", [A_NOT] = "Not", [A_AND] = "And", [A_OR] = "Or",
    [A_BREAK] = "Break", [A_CONTINUE] = "Continue", [A_UNIONNEW] = "UnionLiteral",
    [A_UNIONTAG] = "UnionTag", [A_UNIONHAS] = "UnionHas", [A_UNIONGET] = "UnionPayload",
    [A_FUNREF] = "FunctionValue", [A_CALLVALUE] = "IndirectCall",
    [A_INTERFACEBOX] = "InterfaceValue", [A_INTERFACECALL] = "InterfaceCall",
    [A_PANIC] = "Panic", [A_DEFER] = "Defer", [A_TOSTRING] = "ToString",
    [A_STRINGABLEBOX] = "StringableValue", [A_RECOVER] = "Recover", [A_NUMCAST] = "NumericCast",
    [A_NUMOP] = "NumericOperation", [A_FLOATNEG] = "FloatNegation",
    [A_ZEROSTRUCT] = "ZeroStruct",
    [A_SPAWN] = "Spawn",
};

static void dump_string(const char *bytes, int64_t size)
{
    putchar('"');
    for (int64_t i = 0; i < size; i++)
    {
        unsigned char c = bytes[i];
        if (c == '"' || c == '\\')
            printf("\\%c", c);
        else if (c < 32 || c >= 127)
            printf("\\x%02x", c);
        else
            putchar(c);
    }
    putchar('"');
}

void dump_ast(const ast_node *node, int depth)
{
    if (!node)
        return;
    printf("%*s%s", depth * 2, "", op_names[node->op]);
    switch (node->op)
    {
    case A_IDENT:
    case A_LVIDENT:
    case A_FUNCCALL:
    case A_FUNREF:
        printf(" %s", Gsym[node->v.id].name ? Gsym[node->v.id].name : "<temporary>");
        break;
    case A_FUNCTION:
    {
        printf(" %s(", Gsym[node->v.id].name);
        const char *separator = "";
        for (int i = NSYMBOLS - 1; i > Locls; i--)
            if (Gsym[i].class == C_PARAM)
            {
                printf("%s%s: %s", separator, Gsym[i].name, type_name(Gsym[i].type));
                separator = ", ";
            }
        putchar(')');
        break;
    }
    case A_STRLIT:
        putchar(' ');
        dump_string(node->svalue, node->v.intvalue);
        break;
    case A_INTLIT:
        if (node->type == TYPE_F64)
            printf(" %.17g", (union { int64_t bits; double value; }){.bits = node->v.intvalue}.value);
        else if (node->type == TYPE_U64)
            printf(" %" PRIu64, (uint64_t)node->v.intvalue);
        else
            printf(" %" PRId64, node->v.intvalue);
        break;
    case A_SCALE:
    case A_FIELD:
    case A_FIELDINIT:
    case A_UNIONNEW:
    case A_UNIONHAS:
    case A_UNIONGET:
    case A_INTERFACECALL:
        printf(" %" PRId64, node->v.intvalue);
        break;
    default:
        break;
    }
    if (node->type)
        printf(" : %s", type_name(node->type));
    if (node->span.start.line)
        printf(" @%d:%d", node->span.start.line, node->span.start.column);
    putchar('\n');
    dump_ast(node->left, depth + 1);
    dump_ast(node->mid, depth + 1);
    dump_ast(node->right, depth + 1);
}

void dump_declaration(int id, const char *kind)
{
    printf("  %s %s", kind, Gsym[id].name);
    if (Gsym[id].type)
        printf(" : %s", type_name(Gsym[id].type));
    printf(" @%d:%d\n", Gsym[id].declaration.start.line, Gsym[id].declaration.start.column);
    if (Gsym[id].stype == S_STRUCT)
        for (int i = 0; i < struct_field_count(id); i++)
            printf("    Field %s : %s\n", struct_field_name(id, i), type_name(struct_field_type(id, i)));
    if (Gsym[id].stype == S_ENUM)
        for (int i = 0; i < enum_variant_count(id); i++)
            printf("    Variant %s\n", enum_variant_name(id, i));
    if (Gsym[id].stype == S_UNION)
        for (int i = 0; i < union_variant_count(id); i++)
            printf("    Variant %s : %s\n", union_variant_name(id, i), type_name(union_variant_type(id, i)));
    if (Gsym[id].stype == S_INTERFACE)
        for (int i = 0; i < interface_method_count(id); i++)
        {
            printf("    Method %s(", interface_method_name(id, i));
            for (int p = 0; p < interface_method_param_count(id, i); p++)
                printf("%s%s", p ? ", " : "", type_name(interface_method_param_type(id, i, p)));
            printf(") : %s\n", type_name(interface_method_result(id, i)));
        }
}
