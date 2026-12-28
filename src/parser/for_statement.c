#include <string.h>
#include <internal/parser/statement.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static ast_node *initialize(int id, ast_node *value)
{
    return make_node(A_INIT, make_typed_leaf(A_LVIDENT, id, Gsym[id].type), NULL, value, 0);
}

// might be the worst piece of code i've ever come up with.
static ast_node *collection_loop(int parenthesized)
{
    char name[TEXTLEN + 1];
    if (Token.token != T_IDENT || findlocl(Text) >= 0)
        fatalf("expected a new loop variable on line %d\n", Line);
    strcpy(name, Text);
    source_span span = Token.span;
    match_ident();
    match(T_IN, "in");
    ast_node *source = binexpr(0);
    if (parenthesized)
        match_rparen();
    int type = source->type, base = is_pointer(type) ? value_at(type) : type;
    if (base < TYPE_STRUCT_BASE || base >= TYPE_STRUCT_BASE + NSYMBOLS)
        fatalf("collection must provide length() and get(i64) on line %d\n", Line);
    int owner = base - TYPE_STRUCT_BASE;
    int before = Locls;
    int items = addlocl(NULL, type, S_VAR, C_LOCAL, 1, new_local_offset(type));
    int index = addlocl(NULL, TYPE_I64, S_VAR, C_LOCAL, 1, new_local_offset(TYPE_I64));
    ast_node *length = bind_method(owner, "length", make_typed_leaf(A_IDENT, items, type), source->span, NULL);
    ast_node *get = bind_method(owner, "get", make_typed_leaf(A_IDENT, items, type), source->span,
                                make_typed_leaf(A_IDENT, index, TYPE_I64));
    if (length->type != TYPE_I64 || get->type == TYPE_VOID || Gsym[get->v.id].param_types[1] != TYPE_I64)
        fatalf("expected length() -> i64 and get(i64) -> T on line %d\n", Line);
    int item = addlocl(name, get->type, S_VAR, C_LOCAL, 1, new_local_offset(get->type));
    declare_symbol(item, span, name);
    Gsym[item].mutable = 0;
    LoopDepth++;
    ast_node *body = compound_statement();
    LoopDepth--;
    for (int i = Locls + 1; i <= before; i++)
        Gsym[i].out_of_scope = 1;
    ast_node *init = make_node(A_GLUE, initialize(items, source), NULL,
                               initialize(index, make_typed_leaf(A_INTLIT, 0, TYPE_I64)), 0);
    ast_node *cond = make_typed_node(A_LT, make_typed_leaf(A_IDENT, index, TYPE_I64), NULL, length, 0, TYPE_BOOL);
    ast_node *inc = make_typed_node(A_ADD, make_typed_leaf(A_IDENT, index, TYPE_I64), NULL,
                                    make_typed_leaf(A_INTLIT, 1, TYPE_I64), 0, TYPE_I64);
    body = make_node(A_GLUE, initialize(item, get), NULL, body, 0);
    return make_node(A_GLUE, init, NULL, make_node(A_WHILE, cond, initialize(index, inc), body, 0), 0);
}

ast_node *for_statement(void)
{
    char name[TEXTLEN + 1];
    int type, id;
    match(T_FOR, "for");
    if (Token.token != T_LPAREN)
        return collection_loop(0);
    match_lparen();
    if (Token.token == T_IDENT && resolve_generic_parameter(Text) < 0)
        return collection_loop(1);
    type = parse_type();
    if (!is_integer(type))
        fatalf("for counter must have an integer type on line %d\n", Line);
    if (Token.token != T_IDENT)
        fatalf("identifier expected on line %d\n", Line);
    strcpy(name, Text);
    source_span name_span = Token.span;
    match_ident();
    id = addlocl(name, type, S_VAR, C_LOCAL, 1, new_local_offset(type));
    declare_symbol(id, name_span, name);
    match(T_IN, "in");
    ast_node *start = binexpr(0);
    match(T_DOTDOT, "..");
    ast_node *end = binexpr(0), *step = NULL;
    if (Token.token == T_STEP)
    {
        scan(&Token);
        step = binexpr(0);
    }
    if (!is_integer(start->type) || !is_integer(end->type) || (step && !is_integer(step->type)))
        fatalf("for bounds and step must be integers on line %d\n", Line);
    match_rparen();
    LoopDepth++;
    ast_node *body = compound_statement();
    LoopDepth--;
    int wide = type == TYPE_U64 || start->type == TYPE_U64 || end->type == TYPE_U64;
    int down = start->op == A_INTLIT && end->op == A_INTLIT &&
        (wide ? (uint64_t)start->v.intvalue > (uint64_t)end->v.intvalue : start->v.intvalue > end->v.intvalue);
    if (!step)
        step = make_typed_leaf(A_INTLIT, 1, type);
    ast_node *var = make_typed_leaf(A_IDENT, id, type);
    ast_node *init = make_typed_node(A_ASSIGN, make_typed_leaf(A_LVIDENT, id, type), NULL, start, 0, type);
    int comparison = down ? A_GT : A_LT;
    ast_node *cond = make_typed_node(wide ? A_NUMOP : comparison, var, NULL, end, comparison, TYPE_BOOL);
    ast_node *inc = make_typed_node(A_ASSIGN, make_typed_leaf(A_LVIDENT, id, type), NULL, make_typed_node(down ? A_SUBTRACT : A_ADD, make_typed_leaf(A_IDENT, id, type), NULL, step, 0, type), 0, type);
    return make_node(A_GLUE, init, NULL, make_node(A_WHILE, cond, inc, body, 0), 0);
}
