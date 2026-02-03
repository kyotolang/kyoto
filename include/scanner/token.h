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
    T_EOF, T_PLUS, T_MINUS, T_MUL, T_DIV, T_INTLIT, T_SEMI, T_EQUALS,
    T_IDENT,
    // Keywords
    T_PRINT, T_INT,

    T_LPAREN, T_RPAREN,
  };

#endif //KERN_TOKEN_H