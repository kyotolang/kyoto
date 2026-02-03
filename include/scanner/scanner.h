//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_SCAN_H
#define KERN_SCAN_H

#include <stdio.h>

#include "scanner/token.h"

void scanfile();

int scan(struct token *t);

int scanindent(int c, char *buf, int lim);

#endif // KERN_SCAN_H
