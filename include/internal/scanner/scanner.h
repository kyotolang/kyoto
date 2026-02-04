//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include "token.h"

void scanfile();

int scan(token *t);

int scanindent(int c, char *buf, int lim);
