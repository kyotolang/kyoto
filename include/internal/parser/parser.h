//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <internal/ast/node.h>

int arithop(int token);

ast_node *primary(void);

// TODO: Document the behaviour and especially what `prevtokprec` means (previous token precedence)
ast_node *binexpr(int prevtokprec);
