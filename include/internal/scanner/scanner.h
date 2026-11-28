//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include "token.h"

typedef struct scanner_state
{
    source_pos cursor, last_start, last_token_end, previous_end;
    int putback;
    int brace_depth;
} scanner_state;

void scanner_reset(void);
scanner_state scanner_save(void);
void scanner_restore(scanner_state state);

void scanfile();

int scan(token *t);

int scanindent(int c, char *buf, int lim);
