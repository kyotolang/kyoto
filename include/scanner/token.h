//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_TOKEN_H
#define KERN_TOKEN_H

struct token {
    int token;
    int value;
};

enum {
    T_EOF,

    // Mathematical operations
    T_PLUS, T_MINUS,
    T_MUL, T_DIV,

    // Comparison operators
    T_EQ, T_NE,
    T_LT, T_LE,
    T_GT, T_GE,

    T_INTLIT, T_SEMI, T_ASSIGN, T_IDENT,
    // Keywords
    T_PRINT, T_INT,

    T_LPAREN, T_RPAREN,
};

#endif //KERN_TOKEN_H
