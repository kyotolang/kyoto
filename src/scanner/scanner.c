//
// Created by s chernyavskiy on 03.02.2026.
//

#include <internal/scanner/scanner.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

static int next(void);
static int skip(void);
static void putback(int c);
static void scan_number(int c, token *t);
static int scanstr(void);
static int keyword(char *s);
static source_pos last_start;
static source_pos last_token_end;

void scanner_reset(void)
{
    Line = 1;
    Putback = 0;
    ScannerCursor = (source_pos){0, 1, 1};
    last_start = ScannerCursor;
    last_token_end = ScannerCursor;
    ScannerPreviousEnd = ScannerCursor;
    ScannerActive = 0;
    ScannerBraceDepth = 0;
}

scanner_state scanner_save(void)
{
    return (scanner_state){ScannerCursor, last_start, last_token_end, ScannerPreviousEnd, Putback, ScannerBraceDepth};
}

void scanner_restore(scanner_state state)
{
    ScannerCursor = state.cursor;
    last_start = state.last_start;
    last_token_end = state.last_token_end;
    ScannerPreviousEnd = state.previous_end;
    Putback = state.putback;
    Line = state.cursor.line;
    ScannerActive = 0;
    ScannerBraceDepth = state.brace_depth;
}

int scan(token *t)
{
    int c, tokentype;

    ScannerPreviousEnd = last_token_end;
    c = skip();
    t->span.start = last_start;
    ScannerTokenStart = last_start;
    ScannerActive = 1;

    switch (c)
    {
    case EOF:
        t->token = T_EOF;
        t->span.end = ScannerCursor;
        last_token_end = ScannerCursor;
        ScannerActive = 0;
        return 0;
    case '+':
        t->token = T_PLUS;
        break;
    case '-':
        if ((c = next()) == '>')
        {
            t->token = T_ARROW;
        }
        else
        {
            putback(c);
            t->token = T_MINUS;
        }
        break;
    case '*':
        t->token = T_STAR;
        break;
    case '%':
        t->token = T_PERCENT;
        break;
    case '/':
        t->token = T_SLASH;
        break;
    case ';':
        t->token = T_SEMI;
        break;
    case ',':
        t->token = T_COMMA;
        break;
    case ':':
        c = next();
        if (c == ':')
            t->token = T_SCOPE;
        else
        {
            putback(c);
            t->token = T_COLON;
        }
        break;
    case '&':
        c = next();
        if (c == '&')
            t->token = T_AND;
        else
        {
            putback(c);
            t->token = T_AMPER;
        }
        break;
    case '|':
        if (next() != '|')
            fatalf("expected || on line %d\n", Line);
        t->token = T_OR;
        break;
    case '(':
        t->token = T_LPAREN;
        break;
    case ')':
        t->token = T_RPAREN;
        break;
    case '[':
        t->token = T_LBRACK;
        break;
    case ']':
        t->token = T_RBRACK;
        break;
    case '{':
        t->token = T_LBRACE;
        break;
    case '}':
        t->token = T_RBRACE;
        break;
    case '"':
        t->value = scanstr();
        t->token = T_STRING;
        break;
    case '=':
        if ((c = next()) == '=')
        {
            t->token = T_EQ;
        }
        else
        {
            putback(c);
            t->token = T_ASSIGN;
        }
        break;
    case '!':
        if ((c = next()) == '=')
        {
            t->token = T_NE;
        }
        else
        {
            putback(c);
            t->token = T_NOT;
        }
        break;
    case '<':
        if ((c = next()) == '=')
        {
            t->token = T_LE;
        }
        else
        {
            putback(c);
            t->token = T_LT;
        }
        break;
    case '>':
        if ((c = next()) == '=')
        {
            t->token = T_GE;
        }
        else
        {
            putback(c);
            t->token = T_GT;
        }
        break;
    case '.':
        if ((c = next()) == '.')
        {
            t->token = T_DOTDOT;
        }
        else
        {
            putback(c);
            t->token = T_DOT;
        }
        break;
    default:
        if (isdigit(c))
        {
            scan_number(c, t);
            break;
        }
        if (isalpha(c) || '_' == c)
        {
            scanindent(c, Text, TEXTLEN);

            if ((tokentype = keyword(Text)))
            {
                t->token = tokentype;
                break;
            }

            t->token = T_IDENT;
            break;
        }

        fatalf("bad character %c on line %d\n", c, Line);
    }

    t->span.end = ScannerCursor;
    last_token_end = ScannerCursor;
    if (t->token == T_LBRACE)
        ScannerBraceDepth++;
    else if (t->token == T_RBRACE && ScannerBraceDepth > 0)
        ScannerBraceDepth--;
    ScannerActive = 0;
    return 1;
}

int scanindent(int c, char *buf, int lim)
{
    int i = 0;

    while (isalpha(c) || isdigit(c) || '_' == c)
    {
        if (lim - 1 == i)
        {
            fatalf("identifier is too long on line %d\n", Line);
        }
        if (i < lim - 1)
        {
            buf[i++] = c;
        }

        c = next();
    }

    putback(c);
    buf[i] = '\0';
    return i;
}

static int keyword(char *s)
{
    switch (*s)
    {
    case 'a':
        if (!strcmp(s, "as"))
            return T_AS;
        break;
    case 'b':
        if (!strcmp(s, "break"))
            return T_BREAK;
        if (!strcmp(s, "bool"))
            return T_BOOL;
        break;
    case 'c':
        if (!strcmp(s, "case"))
            return T_CASE;
        if (!strcmp(s, "continue"))
            return T_CONTINUE;
        break;
    case 'd':
        if (!strcmp(s, "default"))
            return T_DEFAULT;
        if (!strcmp(s, "defer"))
            return T_DEFER;
        break;
    case 'e':
        if (!strcmp(s, "else"))
            return T_ELSE;
        if (!strcmp(s, "enum"))
            return T_ENUM;
        break;
    case 'i':
        if (!strcmp(s, "interface"))
            return T_INTERFACE;
        if (!strcmp(s, "import"))
            return T_IMPORT;
        if (!strcmp(s, "if"))
            return T_IF;
        if (!strcmp(s, "i32"))
            return T_I32;
        if (!strcmp(s, "i8"))
            return T_I8;
        if (!strcmp(s, "i16"))
            return T_I16;
        if (!strcmp(s, "i64"))
            return T_I64;
        if (!strcmp(s, "in"))
            return T_IN;
        break;
    case 'r':
        if (!strcmp(s, "return"))
            return T_RETURN;
        break;
    case 'p':
        if (!strcmp(s, "panic"))
            return T_PANIC;
        if (!strcmp(s, "private"))
            return T_PRIVATE;
        break;
    case 'u':
        if (!strcmp(s, "u8"))
            return T_U8;
        if (!strcmp(s, "u16"))
            return T_U16;
        if (!strcmp(s, "u32"))
            return T_U32;
        if (!strcmp(s, "u64"))
            return T_U64;
        if (!strcmp(s, "union"))
            return T_UNION;
        if (!strcmp(s, "unsafe"))
            return T_UNSAFE;
        break;
    case 'v':
        if (!strcmp(s, "var"))
            return T_VAR;
        if (!strcmp(s, "val"))
            return T_VAL;
        if (!strcmp(s, "void"))
            return T_VOID;
        break;
    case 'w':
        if (!strcmp(s, "while"))
            return T_WHILE;
        break;
    case 'f':
        if (!strcmp(s, "f32"))
            return T_F32;
        if (!strcmp(s, "f64"))
            return T_F64;
        if (!strcmp(s, "false"))
            return T_FALSE;
        if (!strcmp(s, "for"))
            return T_FOR;
        if (!strcmp(s, "function"))
            return T_FUNCTION;
        break;
    case 's':
        if (!strcmp(s, "switch"))
            return T_SWITCH;
        if (!strcmp(s, "spawn"))
            return T_SPAWN;
        if (!strcmp(s, "struct"))
            return T_STRUCT;
        if (!strcmp(s, "step"))
            return T_STEP;
        if (!strcmp(s, "syscall"))
            return T_SYSCALL;
        break;
    case 't':
        if (!strcmp(s, "true"))
            return T_TRUE;
        break;
    case 'n':
        if (!strcmp(s, "null"))
            return T_NULL;
        break;
    }
    return 0;
}

static int next(void)
{
    int c;

    last_start = ScannerCursor;

    if (Putback)
    {
        c = Putback;
        Putback = 0;
    }
    else
    {
        c = fgetc(Infile);
    }

    if (c != EOF)
    {
        ScannerCursor.offset++;
        if (c == '\n')
        {
            ScannerCursor.line++;
            ScannerCursor.column = 1;
        }
        else
            ScannerCursor.column++;
        Line = ScannerCursor.line;
    }

    return c;
}

static void putback(int c)
{
    Putback = c;
    ScannerCursor = last_start;
    Line = ScannerCursor.line;
}

static int skip(void)
{
    int c = next();

    if (last_start.offset == 0 && c == 0xef)
    {
        // Count the UTF-8 BOM in source positions, but skip it as a token.
        fpos_t position;
        if (fgetpos(Infile, &position) == 0)
        {
            if (fgetc(Infile) == 0xbb && fgetc(Infile) == 0xbf)
            {
                ScannerCursor.offset += 2;
                ScannerCursor.column += 2;
                c = next();
            }
            else if (fsetpos(Infile, &position) != 0)
            {
                fatalf("cannot restore source position\n");
            }
        }
    }

    while (1)
    {
        while (' ' == c || '\t' == c || '\n' == c || '\r' == c || '\f' == c)
        {
            c = next();
        }

        if (c == '/')
        {
            source_pos slash_start = last_start;
            int n = next();
            if (n == '/')
            {
                while ((c = next()) != '\n' && c != EOF)
                    ;
                continue;
            }
            if (n == '*')
            {
                ScannerTokenStart = slash_start;
                ScannerActive = 1;
                while (1)
                {
                    c = next();
                    if (c == EOF)
                        fatalf("unterminated comment on line %d\n", Line);
                    if (c == '*')
                    {
                        c = next();
                        if (c == '/')
                        {
                            c = next();
                            ScannerActive = 0;
                            break;
                        }
                        putback(c);
                    }
                }
                continue;
            }
            putback(n);
            last_start = slash_start;
            return '/';
        }

        return c;
    }
}

static void scan_number(int c, token *t)
{
    char digits[TEXTLEN + 1];
    int length = 0, floating = 0;
    while (isdigit(c))
    {
        if (length == TEXTLEN)
            fatalf("numeric literal too long on line %d\n", Line);
        digits[length++] = (char)c;
        c = next();
    }
    if (c == '.')
    {
        int following = fgetc(Infile);
        if (following != EOF)
            ungetc(following, Infile);
        if (isdigit(following))
        {
            floating = 1;
            if (length == TEXTLEN)
                fatalf("numeric literal too long on line %d\n", Line);
            digits[length++] = '.';
            c = next();
            while (isdigit(c))
            {
                if (length == TEXTLEN)
                    fatalf("numeric literal too long on line %d\n", Line);
                digits[length++] = (char)c;
                c = next();
            }
        }
    }
    if (c == 'e' || c == 'E')
    {
        floating = 1;
        if (length > TEXTLEN - 2)
            fatalf("numeric literal too long on line %d\n", Line);
        digits[length++] = (char)c;
        c = next();
        if (c == '+' || c == '-')
        {
            digits[length++] = (char)c;
            c = next();
        }
        if (!isdigit(c))
            fatalf("exponent needs digits on line %d\n", Line);
        while (isdigit(c))
        {
            if (length == TEXTLEN)
                fatalf("numeric literal too long on line %d\n", Line);
            digits[length++] = (char)c;
            c = next();
        }
    }
    if (floating)
    {
        digits[length] = '\0';
        double value = strtod(digits, NULL);
        memcpy(&t->value, &value, sizeof(value));
        t->token = T_FLOATLIT;
        putback(c);
        return;
    }
    if (c == 'u')
        fatalf("declare an unsigned integer with an explicit type, e.g. u64 value = 81; on line %d\n", Line);
    putback(c);
    uint64_t value = 0;
    for (int i = 0; i < length; i++)
    {
        unsigned digit = digits[i] - '0';
        if (value > (UINT64_MAX - digit) / 10)
            fatalf("integer literal out of u64 range on line %d\n", Line);
        value = value * 10 + digit;
    }
    t->token = T_INTLIT;
    t->value = value;
}

static int scanstr(void)
{
    int i = 0;
    int c;

    while ((c = next()) != '"' && c != EOF)
    {
        if (c == '\\')
        {
            c = next();
            switch (c)
            {
            case 'n':
                c = '\n';
                break;
            case 't':
                c = '\t';
                break;
            case 'r':
                c = '\r';
                break;
            case '0':
                c = '\0';
                break;
            case '"':
                c = '"';
                break;
            case '\\':
                c = '\\';
                break;
            default:
                fatalf("unknown escape \\%c on line %d\n", c, Line);
            }
        }
        if (i == TEXTLEN)
            fatalf("string too long on line %d\n", Line);
        Text[i++] = (char)c;
    }

    if (c != '"')
        fatalf("expected closing \" on line %d\n", Line);

    Text[i] = '\0';
    return i;
}
