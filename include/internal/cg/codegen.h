//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

#include <internal/ast/node.h>

typedef struct generator generator;

int genAST(ast_node *n, int reg);

void genpreamble();

void genpostamble();

void genfreeregs();

void genprintint(int reg);
