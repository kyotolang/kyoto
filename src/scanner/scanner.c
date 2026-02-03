//
// Created by s chernyavskiy on 03.02.2026.
//

#include <scanner/scanner.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "global/global.h"
#include <scanner/token.h>

char *tokstr[] = {"+", "-", "*", "/", "intlit"};

static int next(void);

static int skip(void);

static void putback(int c);

static int scanint(int c);

static int chrpos(char *s, int c);

void init(FILE *infile) {
    Line = 1;
    Putback = '\n';
    Infile = infile;
}

void scanfile() {
    struct token T;

    while (scan(&T)) {
        printf("Token %s", tokstr[T.token]);
        if (T.token == T_INT)
            printf(", value %d", T.value);
        printf("\n");
    }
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

int scan(struct token *t) {
    int c = skip();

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
        default:
            if (isdigit(c)) {
                t->token = T_INT;
                t->value = scanint(c);
                break;
            }

            printf("bad character %c on line %d\n", c, Line);
            exit(1);
    }

    return 1;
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
    return (int)(p ? p - s : -1);
}
