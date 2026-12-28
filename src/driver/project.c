#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include <internal/global/global.h>
#include <internal/util/util.h>
#include "project.h"
#include <internal/parser/module.h>

static char project_root[PATH_MAX], std_root[PATH_MAX], project_name[TEXTLEN + 1];

int path_root(const char *path)
{
#ifdef _WIN32
    if (path[0] && path[1] == ':' && !strcmp(path + 2, "/"))
        return 1;
    if (!strncmp(path, "//", 2))
    {
        const char *server_end = strchr(path + 2, '/');
        return server_end && !strchr(server_end + 1, '/');
    }
#endif
    return !strcmp(path, "/");
}

void parent_dir(char *path)
{
    char *slash = strrchr(path, '/');
    if (!slash)
        fatalf("invalid absolute path: %s\n", path);
    if (path_root(path))
        return;
    if (slash == path || (slash == path + 2 && path[1] == ':'))
        slash[1] = 0;
    else
        *slash = 0;
}

static int find_project(const char *source, int diagnose)
{
    char path[PATH_MAX], manifest[PATH_MAX], word[TEXTLEN + 1], end;
    if (!realpath(source, path))
    {
        if (diagnose)
            fatalf("unable to find source '%s': %s\n", source, strerror(errno));
        return 0;
    }
    parent_dir(path);
    for (;;)
    {
        if (snprintf(manifest, sizeof(manifest), "%s/kyoto.mod", path) >= (int)sizeof(manifest))
        {
            if (diagnose)
                fatalf("project path too long\n");
            return 0;
        }
        FILE *file = fopen(manifest, "r");
        if (file)
        {
            int valid = fscanf(file, " module %512[a-zA-Z0-9_] %c", word, &end) == 2 && end == ';' &&
                        (isalpha((unsigned char)word[0]) || word[0] == '_');
            fclose(file);
            if (!valid)
            {
                if (diagnose)
                    fatalf("invalid kyoto.mod: expected 'module name;'\n");
                return 0;
            }
            strcpy(project_root, path);
            strcpy(project_name, word);
            return 1;
        }
        if (path_root(path))
        {
            if (diagnose)
                fatalf("no kyoto.mod found above '%s'\n", source);
            return 0;
        }
        parent_dir(path);
    }
}

static int use_stdlib(const char *root)
{
    char check[PATH_MAX];
    if (snprintf(check, sizeof(check), "%s/string.kyo", root) >= (int)sizeof(check))
        fatalf("stdlib path too long\n");
    FILE *file = fopen(check, "r");
    if (!file)
        return 0;
    fclose(file);
    return realpath(root, std_root) != NULL;
}

static const char *relative_to(const char *path, const char *root)
{
    size_t length = strlen(root);
    if (!length || strncmp(path, root, length))
        return NULL;
    if (root[length - 1] == '/')
        return path + length;
    return path[length] == '/' ? path + length + 1 : NULL;
}

void source_module_name(const char *path, char *name, size_t size)
{
    const char *relative = relative_to(path, std_root);
    const char *module = relative ? "std" : project_name;
    if (!relative)
        relative = relative_to(path, project_root);
    if (!relative)
    {
        const char *slash = strrchr(path, '/');
        relative = slash ? slash + 1 : path;
    }
    size_t length = strlen(relative);
    if (length >= 4 && !strcmp(relative + length - 4, ".kyo"))
        length -= 4;
    if (snprintf(name, size, "%s%s%.*s", module, *module ? "/" : "", (int)length, relative) >= (int)size)
        fatalf("source module name too long\n");
}

char *function_trace_name(const char *name, const char *receiver, int pointer)
{
    char module[PATH_MAX + TEXTLEN + 2];
    char trace[PATH_MAX + 3 * TEXTLEN + 10];
    source_module_name(SourcePath, module, sizeof(module));
    if (receiver)
        snprintf(trace, sizeof(trace), "%s.(%s%s).%s", module, pointer ? "*" : "", receiver, name);
    else
        snprintf(trace, sizeof(trace), "%s.%s", module, name);
    char *result = strdup(trace);
    if (!result)
        fatalf("out of memory while recording function name\n");
    return result;
}

static void find_stdlib(const char *compiler_dir)
{
    if (!strcmp(project_name, "std"))
    {
        if (!use_stdlib(project_root))
            fatalf("standard library project has no string.kyo: %s\n", project_root);
        return;
    }
    const char *configured = getenv("KYOTO_STDLIB");
    if (configured && *configured)
    {
        if (!use_stdlib(configured))
            fatalf("KYOTO_STDLIB must point to a directory containing string.kyo: %s\n", configured);
        return;
    }
    char path[PATH_MAX], check[PATH_MAX];
    strcpy(path, compiler_dir);
    for (;;)
    {
        if (snprintf(check, sizeof(check), "%s/std", path) >= (int)sizeof(check))
            fatalf("stdlib path too long\n");
        if (use_stdlib(check))
            return;
        if (path_root(path))
            fatalf("cannot find std/string.kyo near compiler; set KYOTO_STDLIB\n");
        parent_dir(path);
    }
}

void open_project(const char *source, const char *compiler_dir)
{
    find_project(source, 1);
    find_stdlib(compiler_dir);
}

void locate_test_project(const char *source, const char *directory)
{
    if (!find_project(source, 0))
    {
        strcpy(project_root, directory);
        project_name[0] = '\0';
    }
}

void resolve_module_path(const char *file, char *canonical)
{
    char source[PATH_MAX];
    if (!strncmp(file, "std/", 4))
    {
        if (snprintf(source, sizeof(source), "%s/%s.kyo", std_root, file + 4) >= (int)sizeof(source))
            fatalf("import path too long\n");
    }
    else
    {
        size_t n = strlen(project_name);
        if (strncmp(file, project_name, n) || file[n] != '/')
            fatalf("unknown module '%s': expected %s::... or std::...\n", file, project_name);
        if (snprintf(source, sizeof(source), "%s/%s.kyo", project_root, file + n + 1) >= (int)sizeof(source))
            fatalf("import path too long\n");
    }
    if (!realpath(source, canonical))
        fatalf("module '%s' not found: %s\n", file, strerror(errno));
}

void source_prefix(const char *path, char *prefix)
{
    prefix[0] = 0;
    if (!strcmp(project_name, "std"))
    {
        size_t root_length = strlen(project_root), path_length = strlen(path);
        if (strncmp(path, project_root, root_length) || path[root_length] != '/' ||
            path_length < root_length + 6 || strcmp(path + path_length - 4, ".kyo"))
            fatalf("standard library source must be a .kyo file under %s\n", project_root);
        strcpy(prefix, "std");
        size_t length = 3;
        for (size_t i = root_length; i < path_length - 4; i++)
        {
            if (length + 2 > TEXTLEN)
                fatalf("standard library module name too long\n");
            prefix[length++] = path[i] == '/' ? '_' : path[i];
            if (path[i] == '/')
                prefix[length++] = '_';
        }
        prefix[length] = 0;
    }
}
