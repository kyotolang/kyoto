#include <internal/scanner/token.h>
#include <string.h>

#include <internal/util/util.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>

#define PTR_STEP 16
#define MAX_ARRAY_TYPES 1024
static int array_elements[MAX_ARRAY_TYPES];
static int array_count;

int array_of(int element)
{
    for (int i = 0; i < array_count; i++)
        if (array_elements[i] == element)
            return TYPE_ARRAY_BASE + i;
    if (array_count == MAX_ARRAY_TYPES)
        fatalf("too many array types\n");
    array_elements[array_count] = element;
    return TYPE_ARRAY_BASE + array_count++;
}

int is_array(int type) { return type >= TYPE_ARRAY_BASE && type < TYPE_ARRAY_BASE + array_count; }
int array_element(int type)
{
    if (!is_array(type))
        fatalf("array_element() on non-array type %d\n", type);
    return array_elements[type - TYPE_ARRAY_BASE];
}
int is_enum(int type) { return type >= TYPE_ENUM_BASE && type < TYPE_ENUM_BASE + NSYMBOLS; }
int is_union(int type) { return type >= TYPE_UNION_BASE && type < TYPE_UNION_BASE + NSYMBOLS; }
int is_interface(int type) { return type >= TYPE_INTERFACE_BASE && type < TYPE_INTERFACE_BASE + NSYMBOLS; }
#define MAX_FUNCTION_TYPES 300
static struct { int params[6], count, result, unsafe_fn; } function_types[MAX_FUNCTION_TYPES];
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
    if (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_POINTER_BASE)
        return type + TYPE_STRUCT_BASE;
    return type + PTR_STEP;
}

int value_at(int type)
{
    if (!is_pointer(type))
        fatalf("value_at() on non-pointer type %d\n", type);
    return type >= TYPE_STRUCT_POINTER_BASE ? type - TYPE_STRUCT_BASE : type - PTR_STEP;
}

int is_pointer(int type)
{
    return (type >= TYPE_VOID + PTR_STEP && type < TYPE_INTERFACE_BASE) ||
           (type >= TYPE_STRUCT_POINTER_BASE && type < TYPE_STRUCT_POINTER_BASE + NSYMBOLS);
}

int type_size(int type)
{
    if (is_array(type))
        return 8;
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
    case TYPE_BOOL:
        return 1;
    case TYPE_NULL:
        return 0;
    case TYPE_I32:
        return 4;
    case TYPE_I64:
        return 8;
    default:
        fatalf("unknown type %d in type_size()\n", type);
    }
}

const char *type_name(int type)
{
    if (is_array(type))
    {
        static char names[4][80];
        static int next;
        char *name = names[next++ % 4];
        snprintf(name, 80, "array<%.72s>", type_name(array_element(type)));
        return name;
    }
    if (is_interface(type))
        return Gsym[type - TYPE_INTERFACE_BASE].name;
    if (is_enum(type))
        return Gsym[type - TYPE_ENUM_BASE].name;
    if (is_union(type))
        return Gsym[type - TYPE_UNION_BASE].name;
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
    case TYPE_BOOL:
        return "bool";
    case TYPE_NULL:
        return "null";
    default:
        return "?";
    }
}

int type_compatible(int expected, int actual)
{
    if (expected == actual)
        return 1;
    if (actual == TYPE_NULL)
        return is_pointer(expected) || is_array(expected) || is_function_type(expected) || is_interface(expected);
    if (is_interface(expected))
    {
        int concrete = actual >= TYPE_STRUCT_POINTER_BASE && actual < TYPE_STRUCT_POINTER_BASE + NSYMBOLS ?
            actual - TYPE_STRUCT_POINTER_BASE : actual >= TYPE_STRUCT_BASE && actual < TYPE_STRUCT_BASE + NSYMBOLS ?
            actual - TYPE_STRUCT_BASE : -1;
        return struct_implements(expected - TYPE_INTERFACE_BASE, concrete);
    }
    if (expected == TYPE_BOOL || expected == TYPE_NULL)
        return 0;
    if (actual == TYPE_BOOL)
        return expected == TYPE_U8 || expected == TYPE_I32 || expected == TYPE_I64;
    if (is_array(expected) || is_array(actual) || is_enum(expected) || is_enum(actual) ||
        is_union(expected) || is_union(actual) || is_function_type(expected) || is_function_type(actual) ||
        is_type_parameter(expected) || is_type_parameter(actual) || is_interface(actual))
        return 0;
    if (expected == TYPE_VOID || actual == TYPE_VOID ||
        is_pointer(expected) || is_pointer(actual) ||
        expected >= TYPE_STRUCT_BASE || actual >= TYPE_STRUCT_BASE)
        return 0;
    return 1; // Existing numeric conversions remain permitted.
}
