//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

#include <internal/ast/node.h>

typedef struct generator generator;

int gen_if_ast(ast_node *n);

int gen_while_ast(ast_node *n);

int genAST(ast_node *n, int reg, int parent_ast_op);

void genpreamble(const char *entry);
void gen_test_entry(const int *tests, int count);

void genpostamble();

void genfreeregs();

void genprintint(int reg);
int gen_funccall(ast_node *n);

int copy_value(int r, int type);
int format_string(int value, int type);
int gen_stringablebox(ast_node *n);
void gen_string_thunks(void);
