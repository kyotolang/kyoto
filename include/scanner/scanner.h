//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_SCAN_H
#define KERN_SCAN_H

#include <stdio.h>

#include "scanner/token.h"

void init(FILE *infile);

void scanfile();

int scan(struct token *t);

#endif //KERN_SCAN_H
