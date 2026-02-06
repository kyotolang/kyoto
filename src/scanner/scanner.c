//
// Created by s chernyavskiy on 03.02.2026.
//

#include <internal/scanner/scanner.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/scanner/token.h>
#include <internal/util/util.h>

char *tokstr[] = {"+", "-", "*", "/", "intlit"};

static int next(void);

static int skip(void);

static void putback(int c);

static int scanint(int c);

static int chrpos(char *s, int c);

static int keyword(char *s);

void scanfile() {
    token T;

    while (scan(&T)) {
        printf("Token %s", tokstr[T.token]);
        if (T.token == T_INTLIT)
            printf(", value %d", T.value);
        printf("\n");
    }
}

int scan(token *t) {
    int c, tokentype;

    c = skip();

    switch (c) {
        case EOF:
            t->token = T_EOF;
            return 0;
        case '+':
            t->token = T_PLUS;
            break;
        case '-':
            t->token = T_MINUS;
            break;
        case '*':
            t->token = T_MUL;
            break;
        case '/':
            t->token = T_DIV;
            break;
        case ';':
            t->token = T_SEMI;
            break;
        case '(':
            t->token = T_LPAREN;
            break;
        case ')':
            t->token = T_RPAREN;
            break;
        case '=':
            if ((c = next()) == '=') {
                t->token = T_EQ;
            } else {
                putback(c);
                t->token = T_ASSIGN;
            }
            break;
        case '!':
            if ((c = next()) == '=') {
                t->token = T_NE;
            } else {
                fatalf("bad character %c on line %d\n", c, Line);
            }
            break;
        case '<':
            if ((c = next()) == '=') {
                t->token = T_LE;
            } else {
                putback(c);
                t->token = T_LT;
            }
            break;
        case '>':
            if ((c = next()) == '=') {
                t->token = T_GE;
            } else {
                putback(c);
                t->token = T_GT;
            }
            break;
        case '{':
            t->token = T_LBRACE;
            break;
        case '}':
            t->token = T_RBRACE;
            break;
        case '.':
            if ((c = next()) == '.') {
                t->token = T_DOTDOT;
            } else {
                fatalf("bad character %c on line %d, expected '..'\n", c, Line);
            }
            break;
        default:
            if (isdigit(c)) {
                t->value = scanint(c);
                t->token = T_INTLIT;
                break;
            }
            if (isalpha(c) || '_' == c) {
                scanindent(c, Text, TEXTLEN);

                if ((tokentype = keyword(Text))) {
                    t->token = tokentype;
                    break;
                }

                t->token = T_IDENT;
                break;
            }

            fatalf("bad character %c on line %d\n", c, Line);
    }

    return 1;
}

int scanindent(int c, char *buf, int lim) {
    int i = 0;

    while (isalpha(c) || isdigit(c) || '_' == c) {
        if (lim - 1 == i) {
            fatalf("identifier is too long on line %d\n", Line);
        }
        if (i < lim - 1) {
            buf[i++] = c;
        }

        c = next();
    }

    putback(c);
    buf[i] = '\0';
    return i;
}

static int keyword(char *s) {
    switch (*s) {
        case 'e':
            if (!strcmp(s, "else"))
                return T_ELSE;
            break;
        case 'i':
            if (!strcmp(s, "if"))
                return T_IF;
            if (!strcmp(s, "i32"))
                return T_I32;
            if (!strcmp(s, "in"))
                return T_IN;
            break;
        case 'p':
            if (!strcmp(s, "print"))
                return T_PRINT;
            break;
        case 'w':
            if (!strcmp(s, "while"))
                return T_WHILE;
            break;
        case 'f':
            if (!strcmp(s, "for"))
                return T_FOR;
            if (!strcmp(s, "function"))
                return T_FUNCTION;
            break;
        case 's':
            if (!strcmp(s, "step"))
                return T_STEP;
            break;
    }
    return 0;
}

static int next(void) {
    int c;

    if (Putback) {
        c = Putback;
        Putback = 0;
        return c;
    }

    c = fgetc(Infile);
    if ('\n' == c) {
        Line++;
    }

    return c;
}

static void putback(int c) {
    Putback = c;
}

static int skip(void) {
    int c = next();
    while (' ' == c || '\t' == c || '\n' == c || '\r' == c || '\f' == c) {
        c = next();
    }

    return c;
}

static int scanint(int c) {
    int k, v = 0;

    while ((k = chrpos("0123456789", c)) >= 0) {
        v = v * 10 + k;
        c = next();
    }

    putback(c);
    return v;
}

static int chrpos(char *s, int c) {
    char *p = strchr(s, c);
    return (int) (p ? p - s : -1);
}
