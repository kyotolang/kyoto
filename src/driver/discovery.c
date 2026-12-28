#define _XOPEN_SOURCE 700
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "host.h"
#include <internal/global/global.h>
#include <internal/util/util.h>
#include "discovery.h"
#include <internal/scanner/scanner.h>

int is_test_name(const char *name)
{
    size_t length = strlen(name);
    return length >= 5 && !strcmp(name + length - 5, "_Test");
}

static void scan_for_test(void)
{
    jmp_buf recovery;
    ScannerProbe = &recovery;
    // The regular compile reports lexer errors for files containing tests.
    setjmp(recovery);
    scan(&Token);
    ScannerProbe = NULL;
}

static int file_contains_tests(const char *path)
{
    Infile = fopen(path, "r");
    if (!Infile)
        fatalf("unable to read %s: %s\n", path, strerror(errno));
    scanner_reset();
    int found = 0;
    for (scan_for_test(); Token.token != T_EOF; scan_for_test())
    {
        if (ScannerBraceDepth || Token.token != T_FUNCTION)
            continue;
        scan_for_test();
        if (Token.token == T_LPAREN)
        {
            int depth = 1;
            while (depth && Token.token != T_EOF)
            {
                scan_for_test();
                if (Token.token == T_LPAREN)
                    depth++;
                else if (Token.token == T_RPAREN)
                    depth--;
            }
            scan_for_test();
        }
        if (Token.token == T_IDENT && is_test_name(Text))
        {
            found = 1;
            break;
        }
    }
    fclose(Infile);
    Infile = NULL;
    return found;
}

static void add_test_file(struct test_files *files, const char *path)
{
    size_t length = strlen(path);
    if (length < 4 || strcmp(path + length - 4, ".kyo") || !file_contains_tests(path))
        return;
    if (files->count == files->capacity)
    {
        size_t capacity = files->capacity ? files->capacity * 2 : 16;
        char **paths = realloc(files->paths, capacity * sizeof(*paths));
        if (!paths)
            fatalf("out of memory while discovering tests\n");
        files->paths = paths;
        files->capacity = capacity;
    }
    char *copy = strdup(path);
    if (!copy)
        fatalf("out of memory while recording a test file\n");
    files->paths[files->count++] = copy;
}

static int skip_directory(const char *name)
{
    return name[0] == '.' || !strcmp(name, "build") || !strncmp(name, "build-", 6) ||
           !strcmp(name, "testdata");
}

static void walk_test_files(const char *directory, struct test_files *files)
{
#ifdef _WIN32
    char pattern[PATH_MAX];
    if (snprintf(pattern, sizeof(pattern), "%s/*", directory) >= (int)sizeof(pattern))
        fatalf("test directory path too long\n");
    wchar_t *wide = wide_string(pattern);
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(wide, &entry);
    free(wide);
    if (search == INVALID_HANDLE_VALUE)
    {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND)
            return;
        fatalf("cannot read directory %s: Windows error %lu\n", directory, error);
    }
    do
    {
        char name[PATH_MAX], path[PATH_MAX];
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if (!utf8_string(entry.cFileName, name, sizeof(name)))
            fatalf("cannot read a filename in %s\n", directory);
        if (name[0] == '.')
            continue;
        if (snprintf(path, sizeof(path), "%s/%s", directory, name) >= (int)sizeof(path))
            fatalf("test source path too long\n");
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!skip_directory(name))
                walk_test_files(path, files);
        }
        else
            add_test_file(files, path);
    } while (FindNextFileW(search, &entry));
    DWORD error = GetLastError();
    FindClose(search);
    if (error != ERROR_NO_MORE_FILES)
        fatalf("cannot finish reading %s: Windows error %lu\n", directory, error);
#else
    DIR *stream = opendir(directory);
    if (!stream)
        fatalf("cannot read directory %s: %s\n", directory, strerror(errno));
    for (;;)
    {
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry)
        {
            if (errno)
                fatalf("cannot finish reading %s: %s\n", directory, strerror(errno));
            break;
        }
        if (entry->d_name[0] == '.')
            continue;
        char path[PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name) >= (int)sizeof(path))
            fatalf("test source path too long\n");
        struct stat info;
        if (lstat(path, &info) != 0)
            fatalf("cannot inspect %s: %s\n", path, strerror(errno));
        if (S_ISDIR(info.st_mode) && !skip_directory(entry->d_name))
            walk_test_files(path, files);
        else if (S_ISREG(info.st_mode))
            add_test_file(files, path);
    }
    closedir(stream);
#endif
}

static int compare_test_paths(const void *left, const void *right)
{
    return strcmp(*(char *const *)left, *(char *const *)right);
}

static int recursive_test_pattern(const char *pattern)
{
    size_t length = strlen(pattern);
    return length >= 4 && (!strcmp(pattern + length - 4, "/...") ||
                           !strcmp(pattern + length - 4, "\\..."));
}

int is_test_directory(const char *argument, char *path)
{
    int recursive = recursive_test_pattern(argument);
    if (recursive)
    {
        char directory[PATH_MAX];
        size_t length = strlen(argument) - 3;
        if (length >= sizeof(directory))
            fatalf("test directory path too long\n");
        memcpy(directory, argument, length);
        directory[length] = '\0';
        if (!realpath(directory, path))
            fatalf("cannot locate test directory %s: %s\n", directory, strerror(errno));
    }
    else if (!realpath(argument, path))
        fatalf("unable to find source '%s': %s\n", argument, strerror(errno));

#ifdef _WIN32
    wchar_t *wide = wide_string(path);
    DWORD attributes = GetFileAttributesW(wide);
    free(wide);
    int directory = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat info;
    int directory = stat(path, &info) == 0 && S_ISDIR(info.st_mode);
#endif
    if (recursive && !directory)
        fatalf("expected a test directory in '%s'\n", argument);
    return directory;
}

void collect_test_files(const char *directory, struct test_files *files)
{
    walk_test_files(directory, files);
    if (files->count)
        qsort(files->paths, files->count, sizeof(*files->paths), compare_test_paths);
}
