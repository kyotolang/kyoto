#pragma once

#include <internal/global/global.h>
#include <internal/scanner/scanner.h>

typedef struct function_source
{
    int module;
    fpos_t position;
    token first_token;
    scanner_state scanner;
} function_source;

extern char ModulePrefix[TEXTLEN + 1];
int resolve_name(const char *name);
int resolve_qualified(const char *alias, const char *name, source_span span);
void compile_source(const char *path, const char *module);
function_source save_function_source(void);
void remember_generic_function(int function, function_source source);
char *function_trace_name(const char *name, const char *receiver, int pointer);
int specialize_generic_method(int method, int receiver);
int specialize_generic_function(int function, const int *args);
struct ast_node;
struct ast_node *anonymous_function(void);
