//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <internal/ast/node.h>

// TODO: Make deprecated macro and mark this as deprecated.
// Or perhaps wrap it in debug macro. Not sure yet, I'll figure this out later.
int interpretAST(ast_node *n);