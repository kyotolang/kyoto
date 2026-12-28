#pragma once

#include <limits.h>
#include <stdio.h>

#ifdef _WIN32
#include <stdlib.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <wchar.h>
#undef PATH_MAX
#define PATH_MAX 4096

wchar_t *wide_string(const char *text);
char *utf8_string(const wchar_t *wide, char *text, int capacity);
char *realpath(const char *source, char *path);
char *executable_path(char *path);
FILE *host_fopen(const char *path, const char *mode);
int host_remove(const char *path);
void host_temp_dir(char *path);
void host_remove_dir(const char *path);
char *host_getenv(const char *name);
#ifndef KYOTO_HOST_IMPLEMENTATION
#define fopen host_fopen
#define remove host_remove
#define getenv host_getenv
#endif
#else
#include <unistd.h>
#endif

int host_run(char *const args[]);
int host_run_captured(char *const args[], FILE *capture);
