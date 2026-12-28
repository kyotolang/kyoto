#define _XOPEN_SOURCE 700
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "driver/host.h"
#include "driver/build.h"
#include "driver/compiler.h"
#include "driver/project.h"
#include "driver/discovery.h"

#include <internal/global/global.h>
#include <internal/editor/query.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static struct compilation job;
static int test_worker;

static int load_stdin_source(const char *source)
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    if (_isatty(_fileno(stdin)))
#else
    if (isatty(STDIN_FILENO))
#endif
    {
        fprintf(stderr, "--stdin reads source text until EOF; pipe it or use input redirection (for example, kyoto check %s --stdin < %s)\n", source, source);
        return 2;
    }
    if (!realpath(source, job.source_override_path))
        fatalf("unable to find source '%s': %s\n", source, strerror(errno));
    job.source_override_input = tmpfile();
    if (!job.source_override_input)
        fatalf("cannot create temporary source: %s\n", strerror(errno));
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), stdin)) != 0)
        if (fwrite(buffer, 1, count, job.source_override_input) != count)
            fatalf("cannot write temporary source\n");
    if (ferror(stdin))
        fatalf("cannot read standard input\n");
    rewind(job.source_override_input);
    return 0;
}

static int positive_number(const char *text_value)
{
    char *end;
    long value = strtol(text_value, &end, 10);
    return *text_value && !*end && value > 0 && value <= INT_MAX ? (int)value : 0;
}

static char run_directory[PATH_MAX], run_program[PATH_MAX], test_output_path[PATH_MAX];

static void cleanup_run_directory(void)
{
    if (test_output_path[0])
        remove(test_output_path);
    if (run_program[0])
    {
        remove(run_program);
#ifndef _WIN32
        char temporary[PATH_MAX + 3];
        snprintf(temporary, sizeof(temporary), "%s.s", run_program);
        remove(temporary);
        snprintf(temporary, sizeof(temporary), "%s.o", run_program);
        remove(temporary);
#endif
    }
#ifdef _WIN32
    host_remove_dir(run_directory);
#else
    rmdir(run_directory);
#endif
}

static void print_test_summary(const char *source, int failed)
{
    char module[PATH_MAX + TEXTLEN + 2];
    source_module_name(source, module, sizeof(module));
    printf("%s%s\n", failed ? "FAIL     " : "ok        ", module);
}

static void print_captured_output(int status)
{
    FILE *output = fopen(test_output_path, "rb");
    if (!output)
        fatalf("cannot read test output: %s\n", strerror(errno));
    char buffer[4096];
    size_t count;
    int last = EOF;
    while ((count = fread(buffer, 1, sizeof(buffer), output)) != 0)
    {
        fwrite(buffer, 1, count, stdout);
        last = (unsigned char)buffer[count - 1];
    }
    if (ferror(output))
        fatalf("cannot read complete test output: %s\n", strerror(errno));
    fclose(output);
    if (last == EOF)
        printf("process exited with status %d\n", status);
    else if (last != '\n')
        putchar('\n');
}

static void init_run_directory(void)
{
#ifdef _WIN32
    host_temp_dir(run_directory);
#else
    strcpy(run_directory, "/tmp/kyoto-run-XXXXXX");
    if (!mkdtemp(run_directory))
        fatalf("cannot create temporary directory: %s\n", strerror(errno));
#endif
    atexit(cleanup_run_directory);
}

static void init_test_output(void)
{
    if (snprintf(test_output_path, sizeof(test_output_path), "%s/test.log", run_directory) >= (int)sizeof(test_output_path))
    {
        test_output_path[0] = 0;
        fatalf("temporary test output path too long\n");
    }
}

static int run_captured(char *const args[])
{
    FILE *capture = fopen(test_output_path, "wb");
    if (!capture)
        fatalf("cannot open test output: %s\n", strerror(errno));
    int status = host_run_captured(args, capture);
    fclose(capture);
    return status;
}

static int run_file(char **source)
{
    init_run_directory();
    if (snprintf(run_program, sizeof(run_program), "%s/program%s", run_directory, WindowsTarget ? ".exe" : "") >= (int)sizeof(run_program))
    {
        run_program[0] = 0;
        fatalf("temporary executable path too long\n");
    }
    build(&job, source, 1, run_program);
    if (!job.test_mode)
        return host_run((char *[]){run_program, NULL}) != 0;

    init_test_output();
    int failed = 0;
    for (int i = 0; i < job.test_count; i++)
    {
        char index[16];
        snprintf(index, sizeof(index), "%d", i + 1);
        int status = run_captured((char *[]){run_program, index, NULL});
        if (status)
        {
            if (!failed && !test_worker)
                print_test_summary(job.command_source, 1);
            failed = 1;
            printf("--- FAIL: %s:\n", job.test_names[i]);
            print_captured_output(status);
            fflush(stdout);
        }
    }
    if (!failed && !test_worker)
        print_test_summary(job.command_source, 0);
    return failed;
}

static int run_project_tests(char *compiler, const char *directory)
{
    struct test_files files = {0};
    collect_test_files(directory, &files);
    if (!files.count)
        return 0;
    init_run_directory();
    init_test_output();
    int failed = 0;
    for (size_t i = 0; i < files.count; i++)
    {
        char *source = files.paths[i];
        locate_test_project(source, directory);
        int status = run_captured((char *[]){compiler, "test", "--module-worker", source, NULL});
        print_test_summary(source, status != 0);
        if (status)
        {
            print_captured_output(status);
            failed = 1;
        }
        fflush(stdout);
        free(source);
    }
    free(files.paths);
    return failed;
}

static int kyoto_main(int argc, char **argv)
{
    if (argc < 2)
        fatalf("usage: %s build <file.kyo> [-o output] | run|tree|test <file.kyo>\n", argv[0]);
    int symbols_mode = !strcmp(argv[1], "symbols");
    int query_mode = !strcmp(argv[1], "query");
    if (!strcmp(argv[1], "check") || symbols_mode || query_mode)
        CheckMode = 1;
#ifdef _WIN32
    WindowsTarget = 1;
    _setmode(_fileno(stdout), _O_BINARY);
    if (!executable_path(job.compiler_dir))
#else
    if (!realpath("/proc/self/exe", job.compiler_dir))
#endif
        fatalf("cannot locate compiler executable\n");
    parent_dir(job.compiler_dir);

    TreeMode = !strcmp(argv[1], "tree");
    job.test_mode = !strcmp(argv[1], "test");
    if (TreeMode || job.test_mode)
    {
        test_worker = job.test_mode && argc == 4 && !strcmp(argv[2], "--module-worker");
        if (argc != 3 && !test_worker)
            fatalf("usage: %s %s %s\n", argv[0], argv[1],
                   job.test_mode ? "<file.kyo | directory | directory/...>" : "<file.kyo>");
        char **source = &argv[test_worker ? 3 : 2];
        if (job.test_mode && !test_worker)
        {
            if (!is_test_directory(*source, job.command_source))
                return run_file(source);
            char compiler[PATH_MAX];
#ifdef _WIN32
            if (!executable_path(compiler))
#else
            if (!realpath("/proc/self/exe", compiler))
#endif
                fatalf("cannot locate compiler executable\n");
            return run_project_tests(compiler, job.command_source);
        }
        if (!realpath(*source, job.command_source))
            fatalf("unable to find source '%s': %s\n", *source, strerror(errno));
        if (job.test_mode)
            return run_file(source);
        fputs("Module ", stdout);
        json_string(job.command_source);
        putchar('\n');
        compile_files(&job, source, 1, NULL);
        return 0;
    }

    if (!strcmp(argv[1], "lsp"))
    {
        if (argc != 2)
        {
            fprintf(stderr, "usage: %s lsp\n", argv[0]);
            return 2;
        }
        char script[PATH_MAX], compiler[PATH_MAX];
        char directory[PATH_MAX];
        strcpy(directory, job.compiler_dir);
        for (;;)
        {
            if (snprintf(script, sizeof(script), "%s/editor/server.js", directory) >= (int)sizeof(script))
                fatalf("editor service path too long\n");
            FILE *script_file = fopen(script, "r");
            if (script_file)
            {
                fclose(script_file);
                break;
            }
            if (path_root(directory))
                fatalf("cannot find editor/server.js near compiler\n");
            parent_dir(directory);
        }
#ifdef _WIN32
        if (!executable_path(compiler))
#else
        if (!realpath("/proc/self/exe", compiler))
#endif
            fatalf("cannot locate compiler executable\n");
#ifdef _WIN32
        return host_run((char *[]){"node.exe", script, compiler, NULL});
#else
        execlp("node", "node", script, compiler, (char *)NULL);
        fatalf("cannot start Node.js editor service: %s\n", strerror(errno));
#endif
    }

    if (query_mode)
    {
        if ((argc != 6 && argc != 7) ||
            (strcmp(argv[2], "definition") && strcmp(argv[2], "hover") && strcmp(argv[2], "complete")) ||
            (argc == 7 && strcmp(argv[6], "--stdin")))
        {
            fprintf(stderr, "usage: %s query <definition|hover|complete> <file.kyo> <line> <column> [--stdin]\n", argv[0]);
            return 2;
        }
        int line = positive_number(argv[4]), column = positive_number(argv[5]);
        if (!line || !column)
        {
            fprintf(stderr, "line and column must be positive integers\n");
            return 2;
        }
        char *source = argv[3], path[PATH_MAX];
        if (!realpath(source, path))
            fatalf("unable to find source '%s': %s\n", source, strerror(errno));
        if (argc == 7 && load_stdin_source(source))
            return 2;
        jmp_buf query_recovery;
        RecoveryPoint = &query_recovery;
        if (!setjmp(query_recovery))
            compile_files(&job, &source, 1, NULL);
        RecoveryPoint = NULL;
        FILE *input = job.source_override_input ? job.source_override_input : fopen(path, "r");
        if (!input)
            fatalf("unable to open source '%s': %s\n", path, strerror(errno));
        int result = query_source(input, path, argv[2], line, column);
        fclose(input);
        return result;
    }

    if (CheckMode)
    {
        int from_stdin = 0;
        char *source = NULL;
        if (argc == 3 && strcmp(argv[2], "--stdin"))
            source = argv[2];
        else if (argc == 4 && !strcmp(argv[2], "--stdin") && strcmp(argv[3], "--stdin"))
        {
            source = argv[3];
            from_stdin = 1;
        }
        else if (argc == 4 && !strcmp(argv[3], "--stdin") && strcmp(argv[2], "--stdin"))
        {
            source = argv[2];
            from_stdin = 1;
        }
        if (!source)
        {
            fprintf(stderr, "usage: %s %s <file.kyo> [--stdin]\n", argv[0], symbols_mode ? "symbols" : "check");
            return 2;
        }
        if (from_stdin && load_stdin_source(source))
            return 2;
        compile_files(&job, &source, 1, NULL);
        if (symbols_mode)
            emit_source_model();
        if (job.source_override_input)
            fclose(job.source_override_input);
        return DiagnosticCount ? 1 : 0;
    }

    if (!strcmp(argv[1], "build"))
    {
        char *sources[argc], *output = NULL;
        int source_count = 0;
        for (int i = 2; i < argc; i++)
        {
            if (!strcmp(argv[i], "--target"))
            {
                if (++i == argc || strcmp(argv[i], "windows-x86_64"))
                    fatalf("--target expects windows-x86_64\n");
#if !defined(KYOTO_MC) && !defined(_WIN32)
                fatalf("Windows target unavailable: configure with -DKYOTO_WINDOWS_TARGET=ON\n");
#endif
                WindowsTarget = 1;
            }
            else if (!strcmp(argv[i], "-o"))
            {
                if (++i == argc)
                    fatalf("-o requires an output name\n");
                output = argv[i];
            }
            else
                sources[source_count++] = argv[i];
        }
        if (!source_count)
            fatalf("build requires a .kyo source file\n");
        build(&job, sources, source_count, output ? output : WindowsTarget ? "a.exe" : "a.out");
        return 0;
    }

    if (!strcmp(argv[1], "run"))
    {
        if (argc != 3)
            fatalf("usage: %s run <file.kyo>\n", argv[0]);
        return run_file(&argv[2]);
    }

    compile_files(&job, &argv[1], argc - 1, "out.s");
    return 0;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wide)
{
    char *argv[argc + 1];
    for (int i = 0; i < argc; i++)
    {
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide[i], -1, NULL, 0, NULL, NULL);
        argv[i] = size ? malloc((size_t)size) : NULL;
        if (!argv[i] || !utf8_string(wide[i], argv[i], size))
            fatalf("cannot read command-line argument\n");
    }
    argv[argc] = NULL;
    int status = kyoto_main(argc, argv);
    for (int i = 0; i < argc; i++)
        free(argv[i]);
    return status;
}
#else
int main(int argc, char **argv) { return kyoto_main(argc, argv); }
#endif
