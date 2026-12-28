#include <internal/scanner/token.h>
#include <string.h>

#include <internal/util/util.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>

#define RAW_POINTER_BASE 5000
static int pointees[TYPE_ENUM_BASE - RAW_POINTER_BASE];
static int pointer_count;
int is_enum(int type) { return type >= TYPE_ENUM_BASE && type < TYPE_ENUM_BASE + NSYMBOLS; }
int is_union(int type) { return type >= TYPE_UNION_BASE && type < TYPE_UNION_BASE + NSYMBOLS; }
int is_interface(int type) { return type >= TYPE_INTERFACE_BASE && type < TYPE_INTERFACE_BASE + NSYMBOLS; }
#define MAX_FUNCTION_TYPES 300
static struct { int params[MAX_PARAMS], count, result, unsafe_fn; } function_types[MAX_FUNCTION_TYPES];
static int function_count;

int function_type(const int *params, int count, int result, int unsafe_fn)
{
    for (int i = 0; i < function_count; i++)
        if (function_types[i].count == count && function_types[i].result == result &&
            function_types[i].unsafe_fn == unsafe_fn &&
            !memcmp(function_types[i].params, params, count * sizeof(int)))
            return TYPE_FUNCTION_BASE + i;
    if (function_count == MAX_FUNCTION_TYPES)
        fatalf("too many function types\n");
    int id = function_count++;
    memcpy(function_types[id].params, params, count * sizeof(int));
    function_types[id].count = count;
    function_types[id].result = result;
    function_types[id].unsafe_fn = unsafe_fn;
    return TYPE_FUNCTION_BASE + id;
}
int is_function_type(int type) { return type >= TYPE_FUNCTION_BASE && type < TYPE_FUNCTION_BASE + function_count; }
int is_type_parameter(int type) { return type >= TYPE_PARAM_BASE && type < TYPE_PARAM_BASE + 4; }
int function_param_type(int type, int index) { return function_types[type - TYPE_FUNCTION_BASE].params[index]; }
int function_param_count(int type) { return function_types[type - TYPE_FUNCTION_BASE].count; }
int function_result_type(int type) { return function_types[type - TYPE_FUNCTION_BASE].result; }
int function_is_unsafe(int type) { return function_types[type - TYPE_FUNCTION_BASE].unsafe_fn; }

int pointer_to(int type)
{
    if (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_BASE + NSYMBOLS)
        return type + TYPE_STRUCT_BASE;
    for (int i = 0; i < pointer_count; i++)
        if (pointees[i] == type)
            return RAW_POINTER_BASE + i;
    if (pointer_count == TYPE_ENUM_BASE - RAW_POINTER_BASE)
        fatalf("too many pointer types\n");
    pointees[pointer_count] = type;
    return RAW_POINTER_BASE + pointer_count++;
}

int value_at(int type)
{
    if (!is_pointer(type))
        fatalf("value_at() on non-pointer type %d\n", type);
    return type >= TYPE_STRUCT_POINTER_BASE ? type - TYPE_STRUCT_BASE : pointees[type - RAW_POINTER_BASE];
}

int is_pointer(int type)
{
    return (type >= RAW_POINTER_BASE && type < RAW_POINTER_BASE + pointer_count) ||
           (type >= TYPE_STRUCT_POINTER_BASE && type < TYPE_STRUCT_POINTER_BASE + NSYMBOLS);
}

int is_integer(int type)
{
    return (type >= TYPE_U8 && type <= TYPE_I64) ||
           (type >= TYPE_I8 && type <= TYPE_U64);
}

int is_unsigned(int type)
{
    return type == TYPE_U8 || type == TYPE_U16 || type == TYPE_U32 || type == TYPE_U64;
}

int is_float(int type) { return type == TYPE_F32 || type == TYPE_F64; }

int type_size(int type)
{
    if (is_interface(type))
        return 8;
    if (is_enum(type))
        return 8;
    if (is_union(type))
        return 8;
    if (is_function_type(type))
        return 8;
    if (is_type_parameter(type))
        return 8;
    if (is_pointer(type))
        return 8;
    if (type >= TYPE_STRUCT_BASE)
        return 8;
    switch (type)
    {
    case TYPE_VOID:
        return 0;
    case TYPE_U8:
    case TYPE_I8:
    case TYPE_BOOL:
        return 1;
    case TYPE_I16:
    case TYPE_U16:
        return 2;
    case TYPE_NULL:
        return 0;
    case TYPE_I32:
    case TYPE_U32:
    case TYPE_F32:
        return 4;
    case TYPE_I64:
    case TYPE_U64:
    case TYPE_F64:
        return 8;
    default:
        fatalf("unknown type %d in type_size()\n", type);
    }
}

int storage_size(int type)
{
    if (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_POINTER_BASE)
    {
        int size = struct_size(type - TYPE_STRUCT_BASE);
        return size ? size : 8;
    }
    return type_size(type);
}

const char *type_name(int type)
{
    if (is_interface(type))
        return Gsym[type - TYPE_INTERFACE_BASE].name;
    if (is_enum(type))
        return Gsym[type - TYPE_ENUM_BASE].name;
    if (is_union(type))
    {
        int id = type - TYPE_UNION_BASE;
        int args[4], count = generic_struct_arguments(id, args);
        if (!count)
            return Gsym[id].name;
        static char names[16][256];
        static unsigned int next;
        char *name = names[next++ % 16];
        if (count == 1)
            snprintf(name, 256, "option<%.240s>", type_name(args[0]));
        else
            snprintf(name, 256, "result<%.120s, %.120s>", type_name(args[0]), type_name(args[1]));
        return name;
    }
    if (is_function_type(type))
    {
        static char names[4][256];
        static int next;
        char *name = names[next++ % 4];
        int length = snprintf(name, 256, "%sfunction(", function_is_unsafe(type) ? "unsafe " : "");
        for (int i = 0; i < function_param_count(type) && length < 240; i++)
            length += snprintf(name + length, 256 - length, "%s%s", i ? ", " : "", type_name(function_param_type(type, i)));
        snprintf(name + length, 256 - length, ") -> %s", type_name(function_result_type(type)));
        return name;
    }
    if (is_type_parameter(type))
    {
        static char names[4][8];
        static int next;
        char *name = names[next++ % 4];
        snprintf(name, 8, "T%d", type - TYPE_PARAM_BASE);
        return name;
    }
    if (is_pointer(type))
    {
        static char names[4][64];
        static int next;
        char *name = names[next++ % 4];
        const char *base = type_name(value_at(type));
        snprintf(name, 64, "*%.62s", base);
        return name;
    }
    if (type >= TYPE_STRUCT_BASE)
    {
        const char *name = Gsym[type - TYPE_STRUCT_BASE].name;
        return !strcmp(name, "std__string__string") ? "string" : name;
    }
    switch (type)
    {
    case TYPE_VOID:
        return "void";
    case TYPE_U8:
        return "u8";
    case TYPE_I32:
        return "i32";
    case TYPE_I64:
        return "i64";
    case TYPE_I8: return "i8";
    case TYPE_I16: return "i16";
    case TYPE_U16: return "u16";
    case TYPE_U32: return "u32";
    case TYPE_U64: return "u64";
    case TYPE_F32: return "f32";
    case TYPE_F64: return "f64";
    case TYPE_BOOL:
        return "bool";
    case TYPE_NULL:
        return "null";
    default:
        return "?";
    }
}

int is_builtin_sum(int type)
{
    if (!is_union(type))
        return 0;
    int origin = generic_struct_origin(type - TYPE_UNION_BASE);
    return origin && (!strcmp(Gsym[origin - 1].name, "$result") || !strcmp(Gsym[origin - 1].name, "$option"));
}

int is_stringable(int type)
{
    return is_interface(type) && !strcmp(Gsym[type - TYPE_INTERFACE_BASE].name, "std__string__stringable");
}

int type_compatible(int expected, int actual)
{
    if (expected == actual)
        return 1;
    if (is_stringable(expected))
        return actual != TYPE_VOID;
    if (actual == TYPE_NULL)
        return is_pointer(expected) || is_function_type(expected) || is_interface(expected);
    if (is_interface(expected))
    {
        int concrete = actual >= TYPE_STRUCT_POINTER_BASE && actual < TYPE_STRUCT_POINTER_BASE + NSYMBOLS ?
            actual - TYPE_STRUCT_POINTER_BASE : actual >= TYPE_STRUCT_BASE && actual < TYPE_STRUCT_BASE + NSYMBOLS ?
            actual - TYPE_STRUCT_BASE : -1;
        return struct_implements(expected - TYPE_INTERFACE_BASE, concrete);
    }
    if (expected == TYPE_BOOL || expected == TYPE_NULL)
        return 0;
    if (is_float(expected))
        return is_float(actual) || is_integer(actual);
    if (is_float(actual))
        return 0;
    if (actual == TYPE_BOOL)
        return is_integer(expected);
    if (is_enum(expected) || is_enum(actual) ||
        is_union(expected) || is_union(actual) || is_function_type(expected) || is_function_type(actual) ||
        is_type_parameter(expected) || is_type_parameter(actual) || is_interface(actual))
        return 0;
    if (expected == TYPE_VOID || actual == TYPE_VOID ||
        is_pointer(expected) || is_pointer(actual) ||
        expected >= TYPE_STRUCT_BASE || actual >= TYPE_STRUCT_BASE)
        return 0;
    return 1; // Existing numeric conversions remain permitted.
}
