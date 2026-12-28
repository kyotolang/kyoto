//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <internal/ast/node.h>

int arithop(int token);
int parse_type(void);
int parse_constraint(void);
int builtin_union(const char *name);
int parse_generic_instance(int id);
void parse_type_arguments(int *args, int count);
ast_node *coerce_interface(ast_node *value, int expected);
ast_node *interface_call(ast_node *receiver, const char *name, source_span span);
ast_node *member_call(ast_node *receiver, const char *name, source_span span);
int new_local_offset(int type);

ast_node *primary(void);
ast_node *postfix(void);
ast_node *prefix(void);
ast_node *string_comparison(ast_node *left, ast_node *right, int op);
ast_node *binexpr(int prevtokprec);
ast_node *funccall(int id);
ast_node *valuecall(ast_node *callee);
ast_node *bind_method(int struct_id, const char *name, ast_node *receiver, source_span span, ast_node *extra);
ast_node *methodcall(int struct_id, const char *name, ast_node *receiver, source_span span);
ast_node *syscall_call(void);
