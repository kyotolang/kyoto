#pragma once

#include <internal/global/global.h>

extern char ModulePrefix[TEXTLEN + 1];
int resolve_name(const char *name);
int resolve_qualified(const char *alias, const char *name, source_span span);
void compile_source(const char *path, const char *module);
