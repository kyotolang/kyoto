//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/ast/node.h>

#include <stdlib.h>
#include <internal/util/util.h>

ast_node *make_node(int op, ast_node *left, ast_node *mid, ast_node *right, int64_t value)
{
    ast_node *n = malloc(sizeof(ast_node));
    if (n == NULL)
    {
        fatalf("unable to malloc in make_node\n");
    }

    n->op = op;
    n->left = left;
    n->mid = mid;
    n->right = right;
    n->v.intvalue = value;
    n->type = 0;
    n->span = (source_span){0};
    n->svalue = NULL;

    return n;
}

ast_node *make_leaf(int op, int64_t value)
{
    return make_node(op, NULL, NULL, NULL, value);
}

ast_node *make_unary(int op, ast_node *left, int64_t value)
{
    return make_node(op, left, NULL, NULL, value);
}

ast_node *make_typed_leaf(int op, int64_t value, int type)
{
    ast_node *n = make_leaf(op, value);
    n->type = type;
    return n;
}

ast_node *make_typed_node(int op, ast_node *left, ast_node *mid, ast_node *right, int64_t value, int type)
{
    ast_node *n = make_node(op, left, mid, right, value);
    n->type = type;
    return n;
}

ast_node *make_function_node(ast_node *body, int name, int return_type)
{
    ast_node *n = malloc(sizeof(*n));
    if (n == NULL)
        fatalf("unable to malloc in make_function_node\n");
    n->op = A_FUNCTION;
    n->left = body;
    n->mid = NULL;
    n->right = NULL;
    n->v.id = name;
    n->type = return_type;
    n->span = (source_span){0};
    n->svalue = NULL;
    return n;
}
