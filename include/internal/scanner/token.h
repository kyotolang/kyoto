//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct source_pos
{
    size_t offset; // Byte offset in UTF-8 source, zero-based.
    int line;      // One-based.
    int column;    // Byte column, one-based.
} source_pos;

typedef struct source_span
{
    source_pos start, end; // End is exclusive.
} source_span;

typedef struct token token;

struct token
{
    int token;
    uint64_t value;
    source_span span;
};

typedef enum token_kind
{
    T_EOF,

    // Binary operators (kept contiguous for precedence helpers)
    T_PLUS,
    T_MINUS,
    T_STAR,
    T_SLASH,
    T_PERCENT,
    T_EQ,
    T_NE,
    T_LT,
    T_LE,
    T_GT,
    T_GE,
    T_ASSIGN,

    T_INTLIT,
    T_STRING,
    T_SEMI,
    T_IDENT,
    T_LBRACE,
    T_RBRACE,
    T_LPAREN,
    T_RPAREN,
    T_LBRACK,
    T_RBRACK,
    T_COMMA,
    T_COLON,
    T_SCOPE,
    T_AMPER,
    T_NOT,
    T_AND,
    T_OR,

    // Keywords
    T_PRINT,
    T_I32,
    T_I64,
    T_U8,
    T_VOID,
    T_WHILE,
    T_IF,
    T_ELSE,
    T_FOR,
    T_IN,
    T_DOTDOT,
    T_STEP,
    T_FUNCTION,
    T_ARROW,
    T_RETURN,
    T_SYSCALL,
    T_IMPORT,
    T_AS,
    T_VAR,
    T_VAL,
    T_STRUCT,
    T_DOT,
    T_UNSAFE,
    T_PRIVATE,
    T_BREAK,
    T_CONTINUE,
    T_BOOL,
    T_TRUE,
    T_FALSE,
    T_NULL,
    T_ENUM,
    T_UNION,
    T_INTERFACE,
    T_PANIC,
    T_DEFER,
    T_SPAWN,
    T_I8, T_I16, T_U16, T_U32, T_U64, T_F32, T_F64,
    T_FLOATLIT,
    T_SWITCH, T_CASE, T_DEFAULT,
} token_kind;

// Compatibility aliases used elsewhere
#define T_MUL T_STAR
#define T_DIV T_SLASH

typedef enum
{
    TYPE_VOID = 1,
    TYPE_U8,
    TYPE_I32,
    TYPE_I64,
    TYPE_BOOL,
    TYPE_NULL,
    TYPE_I8, TYPE_I16, TYPE_U16, TYPE_U32, TYPE_U64, TYPE_F32, TYPE_F64,
} type_t;

#define MAX_PARAMS 32
#define TYPE_STRUCT_BASE 10000
#define TYPE_STRUCT_POINTER_BASE 20000
#define TYPE_PARAM_BASE 4000
#define TYPE_ENUM_BASE 7000
#define TYPE_UNION_BASE 8500
#define TYPE_FUNCTION_BASE 9600
#define TYPE_INTERFACE_BASE 2500

int pointer_to(int type);
int value_at(int type);
int is_pointer(int type);
int is_integer(int type);
int is_unsigned(int type);
int is_float(int type);
int type_size(int type);
int storage_size(int type);
const char *type_name(int type);
int type_compatible(int expected, int actual);
int is_enum(int type);
int is_union(int type);
int is_interface(int type);
int is_stringable(int type);
int is_builtin_sum(int type);
int function_type(const int *params, int count, int result, int unsafe_fn);
int function_param_type(int type, int index);
int function_param_count(int type);
int function_result_type(int type);
int function_is_unsafe(int type);
int is_function_type(int type);
int is_type_parameter(int type);
