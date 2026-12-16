//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/ast/node.h>

#include <stdlib.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>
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

static ast_node *zero_value(int type, unsigned char *visiting)
{
    int is_struct = type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_BASE + NSYMBOLS;
    int union_type = is_union(type);
    if (!is_struct && !union_type)
        return make_typed_leaf(A_INTLIT, 0, type);

    int id = type - (is_struct ? TYPE_STRUCT_BASE : TYPE_UNION_BASE);
    if (visiting[id])
        fatalf("type %s has no finite zero value on line %d\n", type_name(type), Line);
    visiting[id] = 1;
    ast_node *value;
    if (union_type)
    {
        int payload_type = union_variant_type(id, 0);
        ast_node *payload = payload_type == TYPE_VOID ? NULL : zero_value(payload_type, visiting);
        value = make_typed_node(A_UNIONNEW, payload, NULL, NULL, 0, type);
    }
    else
    {
        ast_node *fields = NULL;
        for (int i = 0; i < struct_field_count(id); i++)
        {
            int field_type = struct_field_type(id, i);
            if (!is_union(field_type) && (field_type < TYPE_STRUCT_BASE || field_type >= TYPE_STRUCT_BASE + NSYMBOLS))
                continue;
            ast_node *init = make_typed_node(A_FIELDINIT, NULL, NULL, zero_value(field_type, visiting),
                                             struct_field_offset(id, i), field_type);
            fields = fields ? make_node(A_GLUE, fields, NULL, init, 0) : init;
        }
        value = make_typed_node(A_ZEROSTRUCT, fields, NULL, NULL, 0, type);
    }
    visiting[id] = 0;
    return value;
}

ast_node *make_zero_value(int type)
{
    unsigned char visiting[NSYMBOLS] = {0};
    return zero_value(type, visiting);
}
