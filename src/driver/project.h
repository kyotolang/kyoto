#pragma once

#include <stddef.h>

int path_root(const char *path);
void parent_dir(char *path);
void source_module_name(const char *path, char *name, size_t size);
void open_project(const char *source, const char *compiler_dir);
void locate_test_project(const char *source, const char *directory);
void resolve_module_path(const char *file, char *canonical);
void source_prefix(const char *path, char *prefix);
