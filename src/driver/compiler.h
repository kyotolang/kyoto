#pragma once

#include "host.h"
#include <internal/global/global.h>

struct compilation
{
    char compiler_dir[PATH_MAX];
    char command_source[PATH_MAX];
    FILE *source_override_input;
    char source_override_path[PATH_MAX];
    int test_mode;
    int test_count;
    const char *test_names[NSYMBOLS];
};

void compile_files(struct compilation *request, char **files, int count, char *assembly);
