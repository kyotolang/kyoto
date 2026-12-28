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

ast_node *single_statement(void)
{
    switch (Token.token)
    {
    case T_PRINT:
        return print_statement();
    case T_I32:
    case T_I64:
    case T_U8:
    case T_I8: case T_I16: case T_U16: case T_U32: case T_U64: case T_F32: case T_F64:
    case T_BOOL:
        return var_declaration();
    case T_STAR:
    {
        fpos_t position;
        if (fgetpos(Infile, &position))
            fatalf("cannot save source position\n");
        scanner_state state = scanner_save();
        token current = Token;
        char saved_text[TEXTLEN + 1];
        strcpy(saved_text, Text);
        do {
            scan(&Token);
        } while (Token.token == T_STAR);
        int variable = Token.token == T_IDENT ? resolve_name(Text) : -1;
        if (fsetpos(Infile, &position))
            fatalf("cannot restore source position\n");
        scanner_restore(state);
        Token = current;
        strcpy(Text, saved_text);
        if (variable >= 0 && Gsym[variable].stype == S_VAR)
            return deref_assignment_statement();
        return var_declaration();
    }
    case T_VAR:
    case T_VAL:
        return var_declaration();
    case T_IDENT:
        if (resolve_name(Text) >= 0 &&
            (Gsym[resolve_name(Text)].stype == S_STRUCT || Gsym[resolve_name(Text)].stype == S_ENUM ||
             Gsym[resolve_name(Text)].stype == S_UNION))
            return var_declaration();
        return assignment_statement();
    case T_FUNCTION:
    case T_SYSCALL:
        return expression_statement();
    case T_PANIC:
    {
        scan(&Token);
        match_lparen();
        ast_node *message = binexpr(0);
        match_rparen();
        if (message->type != TYPE_STRUCT_BASE + findglob("std__string__string"))
        {
            diagnostic_at(message->span);
            fatalf("panic expects a string message on line %d\n", Line);
        }
        match_semi();
        return make_typed_node(A_PANIC, message, NULL, NULL, 0, TYPE_VOID);
    }
    case T_DEFER:
    case T_SPAWN:
    {
        int kind = Token.token;
        scan(&Token);
        int literal = Token.token == T_FUNCTION;
        ast_node *call = binexpr(0);
        if (call->op != A_FUNCCALL && call->op != A_CALLVALUE && call->op != A_INTERFACECALL &&
            !(kind == T_SPAWN && call->op == A_RECOVER && call->left))
        {
            diagnostic_at(call->span);
            fatalf("%s expects a function or method call on line %d\n", kind == T_SPAWN ? "spawn" : "defer", Line);
        }
        if (Token.token == T_SEMI || !literal ||
            (Token.token != T_RBRACE && Token.span.start.line == ScannerPreviousEnd.line))
            match_semi();
        return make_typed_node(kind == T_SPAWN ? A_SPAWN : A_DEFER, call, NULL, NULL, 0, TYPE_VOID);
    }
    case T_UNSAFE:
    {
        scan(&Token);
        UnsafeDepth++;
        ast_node *body = compound_statement();
        UnsafeDepth--;
        return body;
    }
    case T_RETURN:
        return return_statement();
    case T_BREAK:
    case T_CONTINUE:
    {
        int kind = Token.token;
        if (!LoopDepth && (kind == T_CONTINUE || !SwitchDepth))
            fatalf("%s on line %d\n", kind == T_BREAK ? "break outside loop or switch" : "continue outside loop", Line);
        scan(&Token);
        match_semi();
        return make_leaf(kind == T_BREAK ? A_BREAK : A_CONTINUE, 0);
    }
    case T_SWITCH:
        return switch_statement();
    case T_IF:
        return if_statement();
    case T_WHILE:
        return while_statement();
    case T_FOR:
        return for_statement();
    default:
        fatalf("syntax error, token %d on line %d\n", Token.token, Line);
    }
}

ast_node *expression_statement(void)
{
    ast_node *n = binexpr(0);
    match_semi();
    return n;
}

static ast_node *checked_statement(int depth)
{
    if (!CheckMode)
        return single_statement();
    jmp_buf recovery;
    jmp_buf *previous = RecoveryPoint;
    int locals_before = Locls, offset_before = LocalOffset;
    int switches = SwitchDepth, loops = LoopDepth, unsafe_depth = UnsafeDepth;
    source_model_mark model_before = source_model_save();
    volatile int recovering = 0;
    RecoveryPoint = &recovery;
    if (setjmp(recovery))
        recovering = 1;
    if (!recovering)
    {
        ast_node *tree = single_statement();
        RecoveryPoint = previous;
        return tree;
    }
    SwitchDepth = switches;
    LoopDepth = loops;
    UnsafeDepth = unsafe_depth;
    rollback_locals(locals_before, offset_before);
    source_model_restore(model_before);
    while (Token.token != T_EOF)
    {
        if (Token.token == T_RBRACE)
        {
            if (ScannerBraceDepth < depth)
                break;
            if (ScannerBraceDepth == depth)
            {
                scan(&Token);
                break;
            }
        }
        if (Token.token == T_SEMI && ScannerBraceDepth == depth)
        {
            scan(&Token);
            break;
        }
        scan(&Token);
    }
    RecoveryPoint = previous;
    return NULL;
}

static ast_node *statement_list(int in_switch)
{
    ast_node *left = NULL;
    ast_node *tree;

    int depth = ScannerBraceDepth;

    while (Token.token != T_RBRACE && Token.token != T_EOF)
    {
        if (in_switch && (Token.token == T_CASE || Token.token == T_DEFAULT))
            break;
        tree = checked_statement(depth);

        if (tree != NULL)
        {
            if (left == NULL)
                left = tree;
            else
                left = make_node(A_GLUE, left, NULL, tree, 0);
        }
    }
    return left;
}

ast_node *compound_statement(void)
{
    match_lbrace();
    ast_node *body = statement_list(0);
    match_rbrace();
    return body;
}

ast_node *case_statements(void)
{
    return statement_list(1);
}
