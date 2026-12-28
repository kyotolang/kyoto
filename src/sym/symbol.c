#include <internal/sym/symbol.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <internal/global/global.h>
#include <internal/parser/module.h>
#include <internal/util/util.h>

struct field
{
    char *name;
    int type, offset, is_private;
    source_location location;
};
struct layout
{
    struct field fields[32];
    int count;
    char owner[TEXTLEN + 1];
    char *generic_names[4];
    int generic_count;
    int generic_origin;
    int generic_args[4], constraints[4];
};
static struct layout layouts[NSYMBOLS];
static int active_generic_struct = -1;
static const generic_method_scope *active_generic_method;
static struct { char **names; int count, capacity; } enum_variants[NSYMBOLS];
static struct { char *names[32]; int types[32]; int count; } union_variants[NSYMBOLS];
static struct { char *names[16]; int params[16][MAX_PARAMS - 1], counts[16], results[16], count; } interface_methods[NSYMBOLS];
static source_symbol *declarations;
static source_reference *references;
static source_import *imports;
static size_t declaration_count, reference_count, import_count;

static struct layout *struct_layout(int id)
{
    int origin = layouts[id].generic_origin;
    return &layouts[origin ? origin - 1 : id];
}

source_model_mark source_model_save(void)
{
    return (source_model_mark){declaration_count, reference_count, import_count};
}

void source_model_restore(source_model_mark mark)
{
    while (declaration_count > mark.declarations)
    {
        source_symbol *item = &declarations[--declaration_count];
        free(item->name);
        free(item->label);
    }
    while (reference_count > mark.references)
        free(references[--reference_count].name);
    while (import_count > mark.imports)
    {
        free(imports[--import_count].alias);
        free(imports[import_count].prefix);
    }
}

size_t source_declaration_count(void) { return declaration_count; }
size_t source_reference_count(void) { return reference_count; }
size_t source_import_count(void) { return import_count; }
const source_symbol *source_declaration_at(size_t index)
{
    return index < declaration_count ? &declarations[index] : NULL;
}
const source_reference *source_reference_at(size_t index)
{
    return index < reference_count ? &references[index] : NULL;
}
const source_import *source_import_at(size_t index)
{
    return index < import_count ? &imports[index] : NULL;
}

static void append_declaration(const char *name, const char *label, int type, int stype, int symbol_class, int is_private,
                               int symbol_id, int owner_function, int owner_struct, int unsafe_fn,
                               source_location location)
{
    if (!CheckMode)
        return;
    source_symbol *items = realloc(declarations, (declaration_count + 1) * sizeof(*items));
    if (!items)
        fatalf("out of memory while recording declarations\n");
    declarations = items;
    declarations[declaration_count++] = (source_symbol){
        .name = strdup(name), .label = strdup(label), .type = type, .stype = stype, .symbol_class = symbol_class, .is_private = is_private, .symbol_id = symbol_id, .owner_function = owner_function, .owner_struct = owner_struct, .unsafe_fn = unsafe_fn, .location = location};
}

static void append_reference(const char *name, int type, int stype,
                             source_location usage, source_location declaration)
{
    if (!CheckMode)
        return;
    source_reference *items = realloc(references, (reference_count + 1) * sizeof(*items));
    if (!items)
        fatalf("out of memory while recording references\n");
    references = items;
    references[reference_count++] = (source_reference){strdup(name), type, stype, usage, declaration};
}

void declare_symbol(int id, source_span span, const char *label)
{
    Gsym[id].source_path = SourcePath;
    Gsym[id].declaration = span;
    append_declaration(Gsym[id].name, label, Gsym[id].type, Gsym[id].stype, Gsym[id].class, Gsym[id].method_private,
                       id, Gsym[id].class == C_GLOBAL ? -1 : Functionid, -1, Gsym[id].unsafe_fn,
                       (source_location){SourcePath, span});
}

void finish_function(int id, size_t end_offset)
{
    if (!CheckMode)
        return;
    for (size_t i = declaration_count; i > 0; i--)
    {
        source_symbol *item = &declarations[i - 1];
        if (item->symbol_id == id && item->stype == S_FUNC && item->owner_function == -1)
        {
            item->body_end = end_offset;
            return;
        }
    }
}

void declare_import(const char *alias, const char *prefix, source_span span)
{
    if (!CheckMode)
        return;
    source_import *items = realloc(imports, (import_count + 1) * sizeof(*items));
    if (!items)
        fatalf("out of memory while recording imports\n");
    imports = items;
    imports[import_count++] = (source_import){strdup(alias), strdup(prefix), {SourcePath, span}};
}

void reference_symbol(int id, source_span span)
{
    append_reference(Gsym[id].name, Gsym[id].type, Gsym[id].stype,
                     (source_location){SourcePath, span},
                     (source_location){Gsym[id].source_path, Gsym[id].declaration});
}

void reference_field(int id, int field, source_span span)
{
    struct field *item = &struct_layout(id)->fields[field];
    append_reference(item->name, struct_field_type(id, field), S_FIELD,
                     (source_location){SourcePath, span}, item->location);
}

static const char *symbol_kind(int kind)
{
    switch (kind)
    {
    case S_FUNC:
        return "function";
    case S_STRUCT:
        return "struct";
    case S_ENUM:
        return "enum";
    case S_UNION:
        return "union";
    case S_INTERFACE:
        return "interface";
    case S_FIELD:
        return "field";
    default:
        return "variable";
    }
}

void emit_source_location(source_location location)
{
    fputs("{\"path\":", stdout);
    json_string(location.path ? location.path : "");
    printf(",\"start\":{\"line\":%d,\"column\":%d,\"offset\":%zu}",
           location.span.start.line, location.span.start.column, location.span.start.offset);
    printf(",\"end\":{\"line\":%d,\"column\":%d,\"offset\":%zu}}",
           location.span.end.line, location.span.end.column, location.span.end.offset);
}

void emit_source_model(void)
{
    for (size_t i = 0; i < declaration_count; i++)
    {
        source_symbol *item = &declarations[i];
        fputs("{\"kind\":\"declaration\",\"name\":", stdout);
        json_string(item->name);
        fputs(",\"label\":", stdout);
        json_string(item->label);
        fputs(",\"symbol\":", stdout);
        json_string(symbol_kind(item->stype));
        fputs(",\"type\":", stdout);
        json_string(item->stype == S_STRUCT ? "struct" : item->stype == S_ENUM ? "enum" :
                    item->stype == S_UNION ? "union" : item->stype == S_INTERFACE ? "interface" : type_name(item->type));
        printf(",\"private\":%s,\"location\":", item->is_private ? "true" : "false");
        emit_source_location(item->location);
        fputs("}\n", stdout);
    }
    for (size_t i = 0; i < reference_count; i++)
    {
        source_reference *item = &references[i];
        fputs("{\"kind\":\"reference\",\"name\":", stdout);
        json_string(item->name);
        fputs(",\"symbol\":", stdout);
        json_string(symbol_kind(item->stype));
        fputs(",\"type\":", stdout);
        json_string(type_name(item->type));
        fputs(",\"usage\":", stdout);
        emit_source_location(item->usage);
        fputs(",\"definition\":", stdout);
        emit_source_location(item->declaration);
        fputs("}\n", stdout);
    }
}

int add_struct(char *name, const char *owner)
{
    if (findglob(name) >= 0)
        fatalf("duplicate struct %s\n", name);
    int id = addglob(name, 0, S_STRUCT, 0);
    strcpy(layouts[id].owner, owner);
    return id;
}
void begin_generic_struct(int id) { active_generic_struct = id; }
void end_generic_struct(void) { active_generic_struct = -1; }
void constrain_parameter(int id, int constraint)
{
    layouts[id].constraints[layouts[id].generic_count - 1] = constraint;
}

void check_constraint(int constraint, int type)
{
    if (!constraint || is_type_parameter(type))
        return;
    if (constraint == CONSTRAINT_STRINGABLE)
    {
        if (!type_compatible(TYPE_INTERFACE_BASE + findglob("std__string__stringable"), type))
            fatalf("%s does not satisfy stringable on line %d\n", type_name(type), Line);
        return;
    }
    if (!(is_integer(type) || is_float(type) || type == TYPE_BOOL || is_enum(type) ||
          is_pointer(type) || is_function_type(type) || type == TYPE_STRUCT_BASE + findglob("std__string__string")))
        fatalf("%s does not satisfy comparable on line %d\n", type_name(type), Line);
}

void add_generic_parameter(int id, const char *name)
{
    struct layout *layout = &layouts[id];
    if (layout->generic_count == 4)
        fatalf("at most four generic parameters are supported\n");
    for (int i = 0; i < layout->generic_count; i++)
        if (!strcmp(layout->generic_names[i], name))
            fatalf("duplicate generic parameter %s\n", name);
    layout->generic_names[layout->generic_count++] = strdup(name);
}
int resolve_generic_parameter(const char *name)
{
    if (active_generic_method)
        for (int i = 0; i < active_generic_method->count; i++)
            if (!strcmp(active_generic_method->names[i], name))
                return active_generic_method->types[i];
    if (active_generic_struct < 0)
        return -1;
    struct layout *layout = &layouts[active_generic_struct];
    for (int i = 0; i < layout->generic_count; i++)
        if (!strcmp(layout->generic_names[i], name))
            return TYPE_PARAM_BASE + i;
    return -1;
}
int generic_parameter_count(int id) { return layouts[id].generic_count; }

const generic_method_scope *set_generic_method_scope(const generic_method_scope *scope)
{
    const generic_method_scope *previous = active_generic_method;
    active_generic_method = scope;
    return previous;
}

int generic_struct_arguments(int id, int *args)
{
    int origin = layouts[id].generic_origin;
    if (!origin)
        return 0;
    int count = layouts[origin - 1].generic_count;
    memcpy(args, layouts[id].generic_args, count * sizeof(*args));
    return count;
}

int generic_struct_origin(int id) { return layouts[id].generic_origin; }

int callable_symbol(int id)
{
    if (id < 0 || Gsym[id].stype != S_STRUCT)
        return id;
    char name[TEXTLEN + 1];
    int length = snprintf(name, sizeof(name), "%s$factory", Gsym[id].name);
    if (length < 0 || length >= (int)sizeof(name))
        return id;
    int factory = findglob(name);
    return factory < 0 ? id : factory;
}

int has_type_parameter(int type)
{
    if (is_type_parameter(type))
        return 1;
    if (is_pointer(type))
        return has_type_parameter(value_at(type));
    if (is_function_type(type))
    {
        for (int i = 0; i < function_param_count(type); i++)
            if (has_type_parameter(function_param_type(type, i)))
                return 1;
        return has_type_parameter(function_result_type(type));
    }
    if (is_union(type) || (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_POINTER_BASE))
    {
        int args[4], count = generic_struct_arguments(type - (is_union(type) ? TYPE_UNION_BASE : TYPE_STRUCT_BASE), args);
        for (int i = 0; i < count; i++)
            if (has_type_parameter(args[i]))
                return 1;
    }
    return 0;
}

int substitute_type(int type, const int *args, int count)
{
    if (is_type_parameter(type))
    {
        int index = type - TYPE_PARAM_BASE;
        if (index >= count)
            fatalf("missing generic type argument\n");
        return args[index];
    }
    if (is_pointer(type))
        return pointer_to(substitute_type(value_at(type), args, count));
    if (is_function_type(type))
    {
        int params[MAX_PARAMS], param_count = function_param_count(type);
        for (int i = 0; i < param_count; i++)
            params[i] = substitute_type(function_param_type(type, i), args, count);
        return function_type(params, param_count, substitute_type(function_result_type(type), args, count),
                             function_is_unsafe(type));
    }
    if (is_union(type) || (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_POINTER_BASE))
    {
        int base = is_union(type) ? TYPE_UNION_BASE : TYPE_STRUCT_BASE;
        int id = type - base, origin = layouts[id].generic_origin;
        if (origin)
        {
            int nested[4], nested_count = generic_struct_arguments(id, nested);
            for (int i = 0; i < nested_count; i++)
                nested[i] = substitute_type(nested[i], args, count);
            return base + instantiate_struct(origin - 1, nested, nested_count);
        }
    }
    return type;
}

int instantiate_struct(int id, const int *args, int count)
{
    if (count != layouts[id].generic_count || !count)
        fatalf("wrong number of generic arguments for %s\n", Gsym[id].name);
    for (int i = 0; i < count; i++)
        check_constraint(layouts[id].constraints[i], args[i]);
    for (int i = 0; i < Globs; i++)
        if (layouts[i].generic_origin == id + 1 &&
            !memcmp(layouts[i].generic_args, args, count * sizeof(int)))
            return i;
    char name[TEXTLEN + 1];
    int length = snprintf(name, sizeof(name), "%s__inst", Gsym[id].name);
    if (length < 0 || length >= (int)sizeof(name))
        fatalf("generic instance name too long\n");
    for (int i = 0; i < count; i++)
    {
        int added = snprintf(name + length, sizeof(name) - length, "_%d", args[i]);
        if (added < 0 || added >= (int)sizeof(name) - length)
            fatalf("generic instance name too long\n");
        length += added;
    }
    int instance = Gsym[id].stype == S_UNION ? add_union(name) : add_struct(name, layouts[id].owner);
    if (Gsym[id].stype == S_UNION)
        for (int i = 0; i < union_variant_count(id); i++)
            add_union_variant(instance, union_variant_name(id, i),
                              substitute_type(union_variant_type(id, i), args, count));
    struct layout *target = &layouts[instance];
    target->generic_origin = id + 1;
    memcpy(target->generic_args, args, count * sizeof(int));
    Gsym[instance].source_path = Gsym[id].source_path;
    Gsym[instance].declaration = Gsym[id].declaration;
    return instance;
}
int add_enum(char *name)
{
    if (findglob(name) >= 0)
        fatalf("duplicate enum %s\n", name);
    return addglob(name, 0, S_ENUM, 0);
}
void add_enum_variant(int id, const char *name)
{
    int count = enum_variants[id].count;
    if (enum_variant_value(id, name) >= 0)
        fatalf("duplicate variant %s in %s\n", name, Gsym[id].name);
    if (count == enum_variants[id].capacity)
    {
        int capacity = count ? count * 2 : 8;
        char **names = realloc(enum_variants[id].names, capacity * sizeof(*names));
        if (!names)
            fatalf("out of memory growing enum %s\n", Gsym[id].name);
        enum_variants[id].names = names;
        enum_variants[id].capacity = capacity;
    }
    enum_variants[id].names[count] = strdup(name);
    if (!enum_variants[id].names[count])
        fatalf("out of memory adding enum variant\n");
    enum_variants[id].count++;
}
int enum_variant_value(int id, const char *name)
{
    for (int i = 0; i < enum_variants[id].count; i++)
        if (!strcmp(enum_variants[id].names[i], name))
            return i;
    return -1;
}
int enum_variant_count(int id) { return enum_variants[id].count; }
const char *enum_variant_name(int id, int variant) { return enum_variants[id].names[variant]; }
int add_union(char *name)
{
    if (findglob(name) >= 0)
        fatalf("duplicate union %s\n", name);
    return addglob(name, 0, S_UNION, 0);
}
void add_union_variant(int id, const char *name, int type)
{
    int count = union_variants[id].count;
    if (count == 32)
        fatalf("too many variants in %s\n", Gsym[id].name);
    if (union_variant(id, name) >= 0)
        fatalf("duplicate variant %s in %s\n", name, Gsym[id].name);
    union_variants[id].names[count] = strdup(name);
    union_variants[id].types[count] = type;
    union_variants[id].count++;
}
int union_variant(int id, const char *name)
{
    for (int i = 0; i < union_variants[id].count; i++)
        if (!strcmp(union_variants[id].names[i], name))
            return i;
    return -1;
}
int union_variant_type(int id, int variant) { return union_variants[id].types[variant]; }
int union_variant_count(int id) { return union_variants[id].count; }
const char *union_variant_name(int id, int variant) { return union_variants[id].names[variant]; }
int add_interface(char *name)
{
    if (findglob(name) >= 0)
        fatalf("duplicate interface %s\n", name);
    return addglob(name, 0, S_INTERFACE, 0);
}
int interface_method(int id, const char *name)
{
    for (int i = 0; i < interface_methods[id].count; i++)
        if (!strcmp(interface_methods[id].names[i], name))
            return i;
    return -1;
}
void add_interface_method(int id, const char *name, const int *params, int count, int result)
{
    int method = interface_methods[id].count;
    if (method == 16 || count >= MAX_PARAMS || interface_method(id, name) >= 0)
        fatalf("invalid interface method %s\n", name);
    interface_methods[id].names[method] = strdup(name);
    memcpy(interface_methods[id].params[method], params, count * sizeof(int));
    interface_methods[id].counts[method] = count;
    interface_methods[id].results[method] = result;
    interface_methods[id].count++;
}
int interface_method_count(int id) { return interface_methods[id].count; }
const char *interface_method_name(int id, int method) { return interface_methods[id].names[method]; }
int interface_method_param_count(int id, int method) { return interface_methods[id].counts[method]; }
int interface_method_param_type(int id, int method, int index) { return interface_methods[id].params[method][index]; }
int interface_method_result(int id, int method) { return interface_methods[id].results[method]; }
int find_string_override(int type)
{
    int pointer = is_pointer(type);
    int base = pointer ? value_at(type) : type;
    if (base < TYPE_STRUCT_BASE || base >= TYPE_STRUCT_BASE + NSYMBOLS)
        return -1;
    int id = find_method(base - TYPE_STRUCT_BASE, "to_string", pointer);
    return id >= 0 ? id : find_method(base - TYPE_STRUCT_BASE, "to_string", !pointer);
}

const char *struct_display_name(int id)
{
    if (layouts[id].generic_origin)
        id = layouts[id].generic_origin - 1;
    const char *name = Gsym[id].name;
    return layouts[id].owner[0] ? name + strlen(layouts[id].owner) + 2 : name;
}

int interface_implementation(int id, int method, int struct_id)
{
    int implementation = find_method(struct_id, interface_methods[id].names[method], 1);
    if (implementation < 0)
        implementation = find_method(struct_id, interface_methods[id].names[method], 0);
    if (implementation < 0 || Gsym[implementation].method_private || Gsym[implementation].unsafe_fn ||
        Gsym[implementation].nparams != interface_methods[id].counts[method] + 1 ||
        Gsym[implementation].type != interface_methods[id].results[method])
        return -1;
    for (int i = 0; i < interface_methods[id].counts[method]; i++)
        if (Gsym[implementation].param_types[i + 1] != interface_methods[id].params[method][i])
            return -1;
    return implementation;
}
int struct_implements(int id, int struct_id)
{
    if (struct_id < 0 || struct_id >= Globs || Gsym[struct_id].stype != S_STRUCT)
        return 0;
    for (int i = 0; i < interface_method_count(id); i++)
        if (interface_implementation(id, i, struct_id) < 0)
            return 0;
    return 1;
}
int find_declared_method(int struct_id, const char *name, int pointer)
{
    for (int i = 0; i < Globs; i++)
        if (Gsym[i].stype == S_FUNC && Gsym[i].method_owner == struct_id + 1 &&
            Gsym[i].method_pointer == pointer &&
            Gsym[i].method_name && !strcmp(Gsym[i].method_name, name))
            return i;
    return -1;
}
int find_method(int struct_id, const char *name, int pointer)
{
    int method = find_declared_method(struct_id, name, pointer);
    int origin = layouts[struct_id].generic_origin;
    if (method >= 0 || !origin)
        return method;
    method = find_declared_method(origin - 1, name, pointer);
    if (method < 0)
        return -1;
    int args[4], count = generic_struct_arguments(struct_id, args);
    for (int i = 0; i < count; i++)
        if (args[i] != TYPE_PARAM_BASE + i)
            return specialize_generic_method(method, struct_id);
    return method;
}
int has_method_receiver(int struct_id, int pointer)
{
    for (int i = 0; i < Globs; i++)
        if (Gsym[i].stype == S_FUNC && Gsym[i].method_owner == struct_id + 1 &&
            Gsym[i].method_pointer == pointer)
            return 1;
    return 0;
}
const char *struct_module(int id) { return layouts[id].owner; }
void add_field(int id, char *name, int type, int is_private, source_span span)
{
    struct layout *layout = &layouts[id];
    if (layout->count == 32)
        fatalf("too many fields in %s\n", Gsym[id].name);
    if (find_field(id, name) >= 0)
        fatalf("duplicate field %s in %s\n", name, Gsym[id].name);
    struct field *field = &layout->fields[layout->count];
    field->name = strdup(name);
    field->type = type;
    field->is_private = is_private;
    field->location = (source_location){SourcePath, span};
    field->offset = 8 * layout->count++;
    append_declaration(name, name, type, S_FIELD, C_GLOBAL, is_private, -1, -1, id, 0, field->location);
}
int field_visible(int id, int field, const char *module)
{
    struct layout *layout = struct_layout(id);
    return !layout->fields[field].is_private || !strcmp(layout->owner, module);
}
int find_field(int id, char *name)
{
    for (int i = 0; i < struct_field_count(id); i++)
        if (!strcmp(struct_field_name(id, i), name))
            return i;
    return -1;
}
int struct_field_count(int id) { return struct_layout(id)->count; }
int struct_field_type(int id, int field)
{
    // Specialize fields on access so a pointer back to this instance can reuse its type.
    int type = struct_layout(id)->fields[field].type;
    int args[4], count = generic_struct_arguments(id, args);
    return count ? substitute_type(type, args, count) : type;
}
int struct_field_offset(int id, int field) { return struct_layout(id)->fields[field].offset; }
const char *struct_field_name(int id, int field) { return struct_layout(id)->fields[field].name; }
int struct_size(int id) { return struct_field_count(id) * 8; }

int findglob(char *s)
{
    for (int i = 0; i < Globs; i++)
    {
        if (Gsym[i].name != NULL && *s == *Gsym[i].name && !strcmp(s, Gsym[i].name))
            return i;
    }
    return -1;
}

int findlocl(char *s)
{
    for (int i = Locls + 1; i < NSYMBOLS; i++)
    {
        if (!Gsym[i].out_of_scope && Gsym[i].name != NULL && *s == *Gsym[i].name && !strcmp(s, Gsym[i].name))
            return i;
    }
    return -1;
}

int findsymbol(char *s)
{
    int id = findlocl(s);
    if (id != -1)
        return id;
    return findglob(s);
}

int newglob(void)
{
    int p;

    if (Globs >= Locls || Globs >= GlobalSymbolLimit)
        fatalf("too many global symbols (globals=%d)\n", Globs);
    p = Globs++;
    memset(&Gsym[p], 0, sizeof(Gsym[p]));
    return p;
}

int newlocl(void)
{
    int p;

    if ((p = Locls--) <= Globs)
        fatalf("too many local symbols\n");
    memset(&Gsym[p], 0, sizeof(Gsym[p]));
    return p;
}

static int updatesym(int slot, char *name, int type, int stype, int class, int size, int posn)
{
    if (name != NULL)
        Gsym[slot].name = strdup(name);
    Gsym[slot].type = type;
    Gsym[slot].stype = stype;
    Gsym[slot].class = class;
    Gsym[slot].size = size;
    Gsym[slot].posn = posn;
    Gsym[slot].mutable = 1;
    return slot;
}

int addglob(char *name, int type, int stype, int size)
{
    int y;

    if (name != NULL && (y = findglob(name)) != -1)
        return y;

    y = newglob();
    return updatesym(y, name, type, stype, C_GLOBAL, size, 0);
}

int addlocl(char *name, int type, int stype, int class, int size, int posn)
{
    int y;

    if (name != NULL && (y = findlocl(name)) != -1)
        return y;

    y = newlocl();
    return updatesym(y, name, type, stype, class, size, posn);
}

void freeloclsyms(void)
{
    for (int i = Locls + 1; i < NSYMBOLS; i++)
    {
        free(Gsym[i].name);
        free(Gsym[i].method_name);
        free(Gsym[i].trace_name);
        memset(&Gsym[i], 0, sizeof(Gsym[i]));
    }
    Locls = NSYMBOLS - 1;
    LocalOffset = 0;
}

void rollback_globals(int count)
{
    for (int i = count; i < Globs; i++)
    {
        for (int field = 0; field < layouts[i].count; field++)
            free(layouts[i].fields[field].name);
        for (int j = 0; j < layouts[i].generic_count; j++)
            free(layouts[i].generic_names[j]);
        for (int j = 0; j < enum_variants[i].count; j++)
            free(enum_variants[i].names[j]);
        free(enum_variants[i].names);
        memset(&enum_variants[i], 0, sizeof(enum_variants[i]));
        for (int j = 0; j < union_variants[i].count; j++)
            free(union_variants[i].names[j]);
        memset(&union_variants[i], 0, sizeof(union_variants[i]));
        memset(&layouts[i], 0, sizeof(layouts[i]));
        free(Gsym[i].name);
        free(Gsym[i].method_name);
        free(Gsym[i].trace_name);
        memset(&Gsym[i], 0, sizeof(Gsym[i]));
    }
    Globs = count;
}

void rollback_locals(int count, int offset)
{
    for (int i = Locls + 1; i <= count; i++)
    {
        free(Gsym[i].name);
        memset(&Gsym[i], 0, sizeof(Gsym[i]));
    }
    Locls = count;
    LocalOffset = offset;
}

int next_label(void)
{
    static int id = 1;
    return id++;
}
