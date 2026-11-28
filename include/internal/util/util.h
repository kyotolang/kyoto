//
// Created by chernyavskiy on 2/4/26.
//

#pragma once

#include <internal/scanner/token.h>

void fatalf(const char *msg, ...);
void diagnostic_at(source_span span);
void json_string(const char *value);
