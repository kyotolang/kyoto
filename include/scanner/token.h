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
    T_EOF, T_PLUS, T_MINUS, T_MUL, T_DIV, T_INT
};

#endif //KERN_TOKEN_H