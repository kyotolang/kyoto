#include <string.h>
#include <internal/parser/statement.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

ast_node *for_statement(void)
{
    char name[TEXTLEN + 1];
    int type, id;
    match(T_FOR, "for");
    match_lparen();
    type = parse_type();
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
    match_rparen();
    LoopDepth++;
    ast_node *body = compound_statement();
    LoopDepth--;
    int down = start->op == A_INTLIT && end->op == A_INTLIT && start->v.intvalue > end->v.intvalue;
    if (!step)
        step = make_typed_leaf(A_INTLIT, 1, type);
    ast_node *var = make_typed_leaf(A_IDENT, id, type);
    ast_node *init = make_typed_node(A_ASSIGN, make_typed_leaf(A_LVIDENT, id, type), NULL, start, 0, type);
    ast_node *cond = make_typed_node(down ? A_GE : A_LE, var, NULL, end, 0, TYPE_I64);
    ast_node *inc = make_typed_node(A_ASSIGN, make_typed_leaf(A_LVIDENT, id, type), NULL, make_typed_node(down ? A_SUBTRACT : A_ADD, make_typed_leaf(A_IDENT, id, type), NULL, step, 0, type), 0, type);
    return make_node(A_GLUE, init, NULL, make_node(A_WHILE, cond, inc, body, 0), 0);
}
