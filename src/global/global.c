//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/global/global.h>

int Line = 0;
int Putback = 0;
FILE *Infile = NULL;
FILE *Outfile = NULL;
token Token;
char Text[TEXTLEN + 1] = {0};

struct symtable Gsym[NSYMBOLS] = {};
