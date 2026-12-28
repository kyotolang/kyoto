//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KYOTO_SYM_H
#define KYOTO_SYM_H

#include <internal/global/global.h>

typedef struct source_location
{
    const char *path;
    source_span span;
} source_location;

typedef struct source_symbol
{
    char *name, *label;
    int type, stype, symbol_class, is_private, symbol_id, owner_function, owner_struct, unsafe_fn;
    size_t body_end;
    source_location location;
} source_symbol;

typedef struct source_import
{
    char *alias, *prefix;
    source_location location;
} source_import;

typedef struct source_reference
{
    char *name;
    int type, stype;
    source_location usage, declaration;
} source_reference;

typedef struct source_model_mark
{
    size_t declarations, references, imports;
} source_model_mark;

source_model_mark source_model_save(void);
void source_model_restore(source_model_mark mark);
size_t source_declaration_count(void);
size_t source_reference_count(void);
size_t source_import_count(void);
const source_symbol *source_declaration_at(size_t index);
const source_reference *source_reference_at(size_t index);
const source_import *source_import_at(size_t index);
void declare_symbol(int id, source_span span, const char *label);
void finish_function(int id, size_t end_offset);
void declare_import(const char *alias, const char *prefix, source_span span);
void reference_symbol(int id, source_span span);
void reference_field(int id, int field, source_span span);
void emit_source_model(void);
void emit_source_location(source_location location);

enum
{
    S_VAR,
    S_FUNC,
    S_STRUCT,
    S_FIELD,
    S_ENUM,
    S_UNION,
    S_INTERFACE,
};

enum
{
    C_GLOBAL,
    C_LOCAL,
    C_PARAM,
};

int findglob(char *s);
int findlocl(char *s);
int findsymbol(char *s);
int newglob(void);
int newlocl(void);
int addglob(char *name, int type, int stype, int size);
int addlocl(char *name, int type, int stype, int class, int size, int posn);
void freeloclsyms(void);
void rollback_globals(int count);
void rollback_locals(int count, int offset);
int next_label(void);

int add_struct(char *name, const char *owner);
int find_declared_method(int struct_id, const char *name, int pointer);
int find_method(int struct_id, const char *name, int pointer);
int has_method_receiver(int struct_id, int pointer);
const char *struct_module(int id);
void add_field(int id, char *name, int type, int is_private, source_span span);
int field_visible(int id, int field, const char *module);
int find_field(int id, char *name);
int struct_field_count(int id);
int struct_field_type(int id, int field);
int struct_field_offset(int id, int field);
const char *struct_field_name(int id, int field);
int struct_size(int id);
void begin_generic_struct(int id);
void end_generic_struct(void);
enum { CONSTRAINT_NONE, CONSTRAINT_STRINGABLE, CONSTRAINT_COMPARABLE };
void check_constraint(int constraint, int type);
void constrain_parameter(int id, int constraint);
void add_generic_parameter(int id, const char *name);
int resolve_generic_parameter(const char *name);
int generic_parameter_count(int id);
int instantiate_struct(int id, const int *args, int count);
int generic_struct_arguments(int id, int *args);
int generic_struct_origin(int id);
int callable_symbol(int id);
int has_type_parameter(int type);
int substitute_type(int type, const int *args, int count);

typedef struct generic_method_scope
{
    int count;
    char names[4][TEXTLEN + 1];
    int types[4];
} generic_method_scope;

const generic_method_scope *set_generic_method_scope(const generic_method_scope *scope);
int add_enum(char *name);
void add_enum_variant(int id, const char *name);
int enum_variant_value(int id, const char *name);
int enum_variant_count(int id);
const char *enum_variant_name(int id, int variant);
int add_union(char *name);
void add_union_variant(int id, const char *name, int type);
int union_variant(int id, const char *name);
int union_variant_type(int id, int variant);
int union_variant_count(int id);
const char *union_variant_name(int id, int variant);
int add_interface(char *name);
void add_interface_method(int id, const char *name, const int *params, int count, int result);
int interface_method(int id, const char *name);
int interface_method_count(int id);
const char *interface_method_name(int id, int method);
int interface_method_param_count(int id, int method);
int interface_method_param_type(int id, int method, int index);
int interface_method_result(int id, int method);
int interface_implementation(int id, int method, int struct_id);
int find_string_override(int type);
const char *struct_display_name(int id);
int struct_implements(int id, int struct_id);

#endif // KYOTO_SYM_H
