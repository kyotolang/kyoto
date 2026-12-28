#include <inttypes.h>
#include <internal/global/global.h>
#include <internal/scanner/scanner.h>

static const char *category(int kind)
{
    switch (kind)
    {
    case T_SWITCH: return "kw_switch";
    case T_CASE: return "kw_case";
    case T_DEFAULT: return "kw_default";
    case T_EOF: return "eof";
    case T_IDENT: return "identifier";
    case T_INTLIT: return "integer";
    case T_FLOATLIT: return "decimal";
    case T_STRING: return "quoted";
    case T_AS: return "kw_as";
    case T_BOOL: return "kw_bool";
    case T_BREAK: return "kw_break";
    case T_CONTINUE: return "kw_continue";
    case T_DEFER: return "kw_defer";
    case T_ELSE: return "kw_else";
    case T_ENUM: return "kw_enum";
    case T_F32: return "kw_f32";
    case T_F64: return "kw_f64";
    case T_FALSE: return "kw_false";
    case T_FOR: return "kw_for";
    case T_FUNCTION: return "kw_function";
    case T_I16: return "kw_i16";
    case T_I32: return "kw_i32";
    case T_I64: return "kw_i64";
    case T_I8: return "kw_i8";
    case T_IF: return "kw_if";
    case T_IMPORT: return "kw_import";
    case T_IN: return "kw_in";
    case T_INTERFACE: return "kw_interface";
    case T_NULL: return "kw_null";
    case T_PANIC: return "kw_panic";
    case T_PRIVATE: return "kw_private";
    case T_RETURN: return "kw_return";
    case T_SPAWN: return "kw_spawn";
    case T_STEP: return "kw_step";
    case T_STRUCT: return "kw_struct";
    case T_SYSCALL: return "kw_syscall";
    case T_TRUE: return "kw_true";
    case T_U16: return "kw_u16";
    case T_U32: return "kw_u32";
    case T_U64: return "kw_u64";
    case T_U8: return "kw_u8";
    case T_UNION: return "kw_union";
    case T_UNSAFE: return "kw_unsafe";
    case T_VAL: return "kw_val";
    case T_VAR: return "kw_var";
    case T_VOID: return "kw_void";
    case T_WHILE: return "kw_while";
    case T_PLUS: return "plus";
    case T_MINUS: return "minus";
    case T_STAR: return "star";
    case T_SLASH: return "slash";
    case T_PERCENT: return "percent";
    case T_EQ: return "eq";
    case T_NE: return "ne";
    case T_LT: return "lt";
    case T_LE: return "le";
    case T_GT: return "gt";
    case T_GE: return "ge";
    case T_ASSIGN: return "assign";
    case T_SEMI: return "semi";
    case T_LBRACE: return "lbrace";
    case T_RBRACE: return "rbrace";
    case T_LPAREN: return "lparen";
    case T_RPAREN: return "rparen";
    case T_LBRACK: return "lbrack";
    case T_RBRACK: return "rbrack";
    case T_COMMA: return "comma";
    case T_COLON: return "colon";
    case T_SCOPE: return "scope";
    case T_AMPER: return "amper";
    case T_NOT: return "not";
    case T_AND: return "and_op";
    case T_OR: return "or_op";
    case T_DOTDOT: return "dotdot";
    case T_ARROW: return "arrow";
    case T_DOT: return "dot";
    default: return "unexpected";
    }
}

static void print_span(source_pos start, source_pos end, const char *label)
{
    printf("%zu %d %d %zu %d %d %s", start.offset, start.line, start.column,
           end.offset, end.line, end.column, label);
}

int main(int argc, char **argv)
{
    if (argc != 2 || !(Infile = fopen(argv[1], "rb")))
        return 2;
    scanner_reset();
    jmp_buf probe;
    ScannerProbe = &probe;
    if (setjmp(probe))
    {
        print_span(ScannerTokenStart, ScannerCursor, "error");
        putchar('\n');
        fclose(Infile);
        return 1;
    }
    do
    {
        scan(&Token);
        print_span(Token.span.start, Token.span.end, category(Token.token));
        if (Token.token == T_IDENT)
            printf(" %s", Text);
        if (Token.token == T_INTLIT || Token.token == T_STRING)
            printf(" %" PRIu64, Token.value);
        putchar('\n');
    } while (Token.token != T_EOF);
    fclose(Infile);
    return 0;
}
