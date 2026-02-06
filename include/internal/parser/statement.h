//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <internal/ast/node.h>

ast_node *compound_statement(void);

ast_node *assignment_statement(void);

void var_declaration(void);

ast_node *print_statement(void);

ast_node *if_statement(void);

ast_node *while_statement(void);

ast_node *for_statement(void);

ast_node *function_declaration(void);