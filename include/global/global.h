//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_GLOBAL_H
#define KERN_GLOBAL_H

#include <stdio.h>

#include "scanner/token.h"

#ifndef extern_
#define extern_ extern
#endif

extern_ int Line;
extern_ int Putback;
extern_ FILE *Infile;
extern_ FILE *Outfile;
extern_ struct token Token;

#endif //KERN_GLOBAL_H
