#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <wchar.h>
#include <internal/util/util.h>

#undef PATH_MAX
#define PATH_MAX 4096

static wchar_t *wide_string(const char *text)
{
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide = size ? malloc((size_t)size * sizeof(*wide)) : NULL;
    if (!wide || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, size))
        fatalf("cannot convert UTF-8 text to UTF-16\n");
    return wide;
}

static char *utf8_string(const wchar_t *wide, char *text, int capacity)
{
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, text, capacity, NULL, NULL))
    {
        errno = ENAMETOOLONG;
        return NULL;
    }
    return text;
}

static char *windows_path(const wchar_t *wide, char *path)
{
    if (!utf8_string(wide, path, PATH_MAX))
        return NULL;
    for (char *p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
    return path;
}

static char *realpath(const char *source, char *path)
{
    wchar_t *wide = wide_string(source);
    HANDLE file = CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wide);
    if (file == INVALID_HANDLE_VALUE)
    {
        errno = ENOENT;
        return NULL;
    }
    wchar_t resolved[PATH_MAX];
    DWORD length = GetFinalPathNameByHandleW(file, resolved, PATH_MAX, FILE_NAME_NORMALIZED);
    CloseHandle(file);
    if (!length || length >= PATH_MAX)
    {
        errno = ENAMETOOLONG;
        return NULL;
    }
    if (!wcsncmp(resolved, L"\\\\?\\UNC\\", 8))
    {
        resolved[6] = L'\\';
        return windows_path(resolved + 6, path);
    }
    return windows_path(resolved + 4, path);
}

static char *executable_path(char *path)
{
    wchar_t wide[PATH_MAX];
    DWORD length = GetModuleFileNameW(NULL, wide, PATH_MAX);
    return length && length < PATH_MAX ? windows_path(wide, path) : NULL;
}

static FILE *host_fopen(const char *path, const char *mode)
{
    wchar_t *wide = wide_string(path);
    FILE *file = _wfopen(wide, *mode == 'r' ? L"rb" : L"wb");
    free(wide);
    return file;
}

static int host_remove(const char *path)
{
    wchar_t *wide = wide_string(path);
    int status = _wremove(wide);
    free(wide);
    return status;
}

static void host_temp_dir(char *path)
{
    wchar_t base[MAX_PATH], directory[MAX_PATH];
    DWORD length = GetTempPathW(MAX_PATH, base);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(base, L"kyo", 0, directory))
        fatalf("cannot reserve a Windows temporary path\n");
    if (!DeleteFileW(directory) || !CreateDirectoryW(directory, NULL) || !windows_path(directory, path))
        fatalf("cannot create a Windows temporary directory\n");
}

static void host_remove_dir(const char *path)
{
    wchar_t *wide = wide_string(path);
    RemoveDirectoryW(wide);
    free(wide);
}

static char *host_getenv(const char *name)
{
    wchar_t *wide = wide_string(name);
    const wchar_t *value = _wgetenv(wide);
    free(wide);
    if (!value)
        return NULL;
    static char text[PATH_MAX];
    return utf8_string(value, text, sizeof(text));
}

static wchar_t *quoted_argument(const char *argument)
{
    wchar_t *wide = wide_string(argument);
    wchar_t *quoted = malloc((2 * wcslen(wide) + 3) * sizeof(*quoted));
    if (!quoted)
        fatalf("out of memory while quoting argument\n");
    wchar_t *out = quoted;
    *out++ = L'"';
    size_t slashes = 0;
    for (const wchar_t *p = wide; ; p++)
    {
        if (*p == L'\\')
        {
            slashes++;
            continue;
        }
        size_t count = (*p == L'"' || !*p) ? slashes * 2 : slashes;
        while (count--)
            *out++ = L'\\';
        slashes = 0;
        if (!*p)
            break;
        if (*p == L'"')
            *out++ = L'\\';
        *out++ = *p;
    }
    *out++ = L'"';
    *out = 0;
    free(wide);
    return quoted;
}

static int host_run(char *const args[])
{
    int count = 0;
    while (args[count])
        count++;
    wchar_t *program = wide_string(args[0]);
    wchar_t *quoted[count + 1];
    for (int i = 0; i < count; i++)
        quoted[i] = quoted_argument(args[i]);
    quoted[count] = NULL;
    intptr_t code = _wspawnvp(_P_WAIT, program, (const wchar_t *const *)quoted);
    for (int i = 0; i < count; i++)
        free(quoted[i]);
    free(program);
    return (int)code;
}

static int host_run_captured(char *const args[], FILE *capture)
{
    HANDLE output, self = GetCurrentProcess();
    if (!DuplicateHandle(self, (HANDLE)_get_osfhandle(_fileno(capture)), self,
                         &output, 0, TRUE, DUPLICATE_SAME_ACCESS))
        fatalf("cannot prepare test output: Windows error %lu\n", GetLastError());

    int count = 0;
    while (args[count])
        count++;
    wchar_t *quoted[count];
    size_t length = 0;
    for (int i = 0; i < count; i++)
    {
        quoted[i] = quoted_argument(args[i]);
        length += wcslen(quoted[i]) + 1;
    }
    wchar_t *application = wide_string(args[0]);
    wchar_t *command = malloc(length * sizeof(*command));
    if (!command)
        fatalf("cannot allocate the test command line\n");
    wchar_t *tail = command;
    for (int i = 0; i < count; i++)
    {
        size_t size = wcslen(quoted[i]);
        wmemcpy(tail, quoted[i], size);
        tail += size;
        *tail++ = i + 1 == count ? L'\0' : L' ';
        free(quoted[i]);
    }
    STARTUPINFOW startup = {0};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = startup.hStdError = output;
    PROCESS_INFORMATION process;
    BOOL started = CreateProcessW(application, command, NULL, NULL, TRUE, 0,
                                  NULL, NULL, &startup, &process);
    DWORD error = started ? 0 : GetLastError();
    free(command);
    free(application);
    CloseHandle(output);
    if (!started)
        fatalf("cannot start test executable: Windows error %lu\n", error);
    CloseHandle(process.hThread);
    DWORD status = 0;
    if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(process.hProcess, &status))
    {
        error = GetLastError();
        CloseHandle(process.hProcess);
        fatalf("cannot read test exit status: Windows error %lu\n", error);
    }
    CloseHandle(process.hProcess);
    return (int)status;
}

#define fopen host_fopen
#define remove host_remove
#define getenv host_getenv
