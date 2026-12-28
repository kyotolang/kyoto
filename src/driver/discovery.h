#pragma once

#include <stddef.h>

struct test_files
{
    char **paths;
    size_t count, capacity;
};

int is_test_name(const char *name);
int is_test_directory(const char *argument, char *path);
void collect_test_files(const char *directory, struct test_files *files);
