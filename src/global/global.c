//
// Created by s chernyavskiy on 03.02.2026.
//

#include "global/global.h"

int Line = 0;
int Putback = 0;
FILE *Infile = NULL;
struct token Token;
char Text[TEXTLEN + 1] = {0};
struct symtable Gsym[NSYMBOLS] = {};