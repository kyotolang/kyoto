//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

#include <internal/scanner/token.h>

#define NOREG (-1)

typedef enum ast_node_kind
{
    A_ADD = 1,
    A_SUBTRACT,
    A_MULTIPLY,
    A_DIVIDE,
    A_MODULO,
    A_EQ,
    A_NE,
    A_LT,
    A_LE,
    A_GT,
    A_GE,
    A_INTLIT,
    A_IDENT,
    A_LVIDENT,
    A_ASSIGN,
    A_INIT,
    A_GLUE,
    A_IF,
    A_SWITCH,
    A_CASE,
    A_WHILE,
    A_PRINT,
    A_FUNCTION,
    A_RETURN,
    A_FUNCCALL,
    A_ADDR,
    A_DEREF,
    A_SCALE,
    A_STRLIT,
    A_SYSCALL,
    A_STRUCTLIT,
    A_FIELDINIT,
    A_FIELD,
    A_ALLOC,
    A_NOT,
    A_AND,
    A_OR,
    A_BREAK,
    A_CONTINUE,
    A_UNIONNEW,
    A_UNIONTAG,
    A_UNIONHAS,
    A_UNIONGET,
    A_FUNREF,
    A_CALLVALUE,
    A_INTERFACEBOX,
    A_INTERFACECALL,
    A_PANIC,
    A_DEFER,
    A_TOSTRING,
    A_STRINGABLEBOX,
    A_ZEROSTRUCT,
    A_SPAWN,
    A_RECOVER,
    A_NUMCAST,
    A_NUMOP,
    A_FLOATNEG,
} ast_node_kind;

enum runtime_call
{
    RUNTIME_IO_WRITE = 1,
    RUNTIME_IO_EXIT,
    RUNTIME_IO_READ,
    RUNTIME_MEMMOVE,
    RUNTIME_MEMZERO,
    RUNTIME_ATOMIC_LOAD,
    RUNTIME_ATOMIC_STORE,
    RUNTIME_ATOMIC_EXCHANGE,
    RUNTIME_ATOMIC_COMPARE_EXCHANGE,
    RUNTIME_ATOMIC_FETCH_ADD,
    RUNTIME_PARK_UNTIL,
    RUNTIME_WAKE_VALUE,
};

typedef struct ast_node ast_node;

struct ast_node
{
    ast_node_kind op;
    ast_node *left;
    ast_node *mid;
    ast_node *right;

    union
    {
        int64_t intvalue;
        int id;
        int size; // A_SCALE size
    } v;

    int type;
    source_span span;
    char *svalue; // A_STRLIT contents, A_FUNCCALL name is in v.id
};

ast_node *make_node(int op, ast_node *left, ast_node *mid, ast_node *right, int64_t value);

ast_node *make_leaf(int op, int64_t value);

ast_node *make_unary(int op, ast_node *left, int64_t value);

ast_node *make_typed_leaf(int op, int64_t value, int type);

ast_node *make_typed_node(int op, ast_node *left, ast_node *mid, ast_node *right, int64_t value, int type);

ast_node *make_function_node(ast_node *body, int name, int return_type);
ast_node *make_zero_value(int type);
void dump_ast(const ast_node *node, int depth);
void dump_declaration(int id, const char *kind);
