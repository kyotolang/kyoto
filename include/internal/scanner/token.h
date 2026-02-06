//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

typedef struct token token;

struct token {
    int token;
    int value;
};

typedef enum token_kind {
    T_EOF,

    // Mathematical operations
    T_PLUS, T_MINUS,
    T_MUL, T_DIV,

    // Comparison operators
    T_EQ, T_NE,
    T_LT, T_GT,
    T_LE, T_GE,

    T_INTLIT, T_SEMI, T_ASSIGN, T_IDENT,
    T_LBRACE, T_RBRACE, T_LPAREN, T_RPAREN,
    // Keywords
    T_PRINT, T_I32, T_WHILE,

    T_IF, T_ELSE,

    T_FOR, T_IN, T_DOTDOT, T_STEP,

    T_FUNCTION, T_ARROW,

    T_VOID,
} token_kind;

typedef enum {
    TYPE_VOID = 0,
    TYPE_I32,
} type_t;
