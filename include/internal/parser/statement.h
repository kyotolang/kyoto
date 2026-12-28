//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <internal/ast/node.h>

ast_node *compound_statement(void);
ast_node *single_statement(void);
ast_node *assignment_statement(void);
ast_node *deref_assignment_statement(void);
ast_node *var_declaration(void);
ast_node *print_statement(void);
ast_node *return_statement(void);
ast_node *if_statement(void);
ast_node *switch_statement(void);
ast_node *case_statements(void);
ast_node *while_statement(void);
ast_node *for_statement(void);
enum { FUNCTION_COMPLETE = -1, FUNCTION_SIGNATURE = -2, FUNCTION_LITERAL = -5 };
ast_node *function_declaration(int receiver, const int *type_args, const char *instance_name, int declaration);
ast_node *expression_statement(void);
void struct_declaration(void);
void enum_declaration(void);
void union_declaration(void);
void interface_declaration(void);
