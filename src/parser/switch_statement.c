#include <internal/parser/statement.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/parser/module.h>
#include <internal/scanner/scanner.h>
#include <internal/scanner/token.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static ast_node *case_constant(int type)
{
    if (type == TYPE_U64 && Token.token == T_INTLIT)
    {
        ast_node *literal = make_typed_leaf(A_INTLIT, (int64_t)Token.value, TYPE_U64);
        scan(&Token);
        return literal;
    }
    ast_node *value = binexpr(0);
    if (value->op == A_SUBTRACT && value->left->op == A_INTLIT && !value->left->v.intvalue &&
        value->right->op == A_INTLIT && value->right->v.intvalue >= 0 && is_integer(value->type))
        value = make_typed_leaf(A_INTLIT, -value->right->v.intvalue, value->type);
    if ((value->op != A_INTLIT && value->op != A_STRLIT) ||
        (value->type != type && !(is_integer(type) && is_integer(value->type))))
        fatalf("case expects a constant of type %s on line %d\n", type_name(type), Line);
    if (is_integer(type))
    {
        int bits = 8 * type_size(type);
        int64_t x = value->v.intvalue;
        int fits = 1;
        if (is_unsigned(type))
            fits = (value->type == TYPE_U64 || x >= 0) &&
                   (bits == 64 || (uint64_t)x < (UINT64_C(1) << bits));
        else if (bits < 64)
        {
            int64_t limit = INT64_C(1) << (bits - 1);
            fits = x >= -limit && x < limit;
        }
        if (!fits)
            fatalf("case value out of range for %s on line %d\n", type_name(type), Line);
        value->type = type;
    }
    return value;
}

static ast_node *case_comparison(int slot, int type, int text, ast_node **labels)
{
    source_span span = Token.span;
    ast_node *value = case_constant(type);
    for (ast_node *entry = *labels; entry; entry = entry->right)
    {
        ast_node *previous = entry->left;
        if (previous->v.intvalue == value->v.intvalue &&
            (!text || !memcmp(previous->svalue, value->svalue, value->v.intvalue)))
        {
            diagnostic_at(span);
            fatalf("duplicate case on line %d\n", span.start.line);
        }
    }
    *labels = make_node(A_GLUE, value, NULL, *labels, 0);
    ast_node *item = make_typed_leaf(A_IDENT, slot, type);
    return text ? string_comparison(item, value, T_EQ) :
        make_typed_node(A_EQ, item, NULL, value, 0, TYPE_BOOL);
}

static ast_node *case_condition(void)
{
    ast_node *condition = binexpr(0);
    if (Token.token == T_ASSIGN)
    {
        diagnostic_at(Token.span);
        fatalf("assignment in case: use == for comparison on line %d\n", Line);
    }
    if (condition->type != TYPE_BOOL)
    {
        diagnostic_at(condition->span);
        fatalf("case condition expects bool, got %s on line %d\n", type_name(condition->type), Line);
    }
    return condition;
}

ast_node *switch_statement(void)
{
    match(T_SWITCH, "switch");
    ast_node *init = NULL;
    int slot = -1, type = TYPE_VOID, text = 0;
    if (Token.token != T_LBRACE)
    {
        match_lparen();
        ast_node *subject = binexpr(0);
        match_rparen();
        type = subject->type;
        text = type == TYPE_STRUCT_BASE + findglob("std__string__string");
        if (!is_integer(type) && !is_enum(type) && type != TYPE_BOOL && !text)
            fatalf("switch expects an integer, bool, enum or string on line %d\n", Line);

        // All comparisons read the same slot, even if the subject has side effects.
        slot = addlocl(NULL, type, S_VAR, C_LOCAL, 1, new_local_offset(type));
        init = make_node(A_INIT, make_typed_leaf(A_LVIDENT, slot, type), NULL, subject, 0);
    }
    ast_node *branches = NULL, **tail = &branches;
    ast_node *fallback = NULL, *labels = NULL;
    int count = 0, has_default = 0;
    match_lbrace();
    SwitchDepth++;
    while (Token.token != T_RBRACE && Token.token != T_EOF)
    {
        ast_node *test = NULL;
        if (Token.token == T_DEFAULT)
        {
            if (has_default)
                fatalf("duplicate default in switch on line %d\n", Line);
            has_default = 1;
            scan(&Token);
        }
        else
        {
            match(T_CASE, "case or default");
            for (;;)
            {
                ast_node *condition = init ? case_comparison(slot, type, text, &labels) : case_condition();
                count++;
                test = test ? make_typed_node(A_OR, test, NULL, condition, 0, TYPE_BOOL) : condition;
                if (Token.token != T_COMMA)
                    break;
                scan(&Token);
            }
        }
        match(T_COLON, ":");
        int before = Locls;
        ast_node *body = Token.token == T_LBRACE ? compound_statement() : case_statements();
        for (int i = Locls + 1; i <= before; i++)
            Gsym[i].out_of_scope = 1;
        if (!test)
            fallback = body;
        else
        {
            *tail = make_node(A_CASE, test, body, NULL, 0);
            tail = &(*tail)->right;
        }
    }
    SwitchDepth--;
    match_rbrace();
    int exhaustive = (type == TYPE_BOOL && count == 2) ||
                     (is_enum(type) && count == enum_variant_count(type - TYPE_ENUM_BASE));
    if (has_default)
        exhaustive = fallback != NULL;
    return make_node(A_SWITCH, init, branches, fallback, exhaustive);
}
