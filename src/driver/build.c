#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include <internal/global/global.h>
#include <internal/util/util.h>
#include "build.h"
#include "compiler.h"

#ifndef _WIN32
static int safe_output_name(char *name)
{
    for (; *name; name++)
        if (!isalnum((unsigned char)*name) && !strchr("._/-", *name))
            return 0;
    return 1;
}
#endif

static void run_build_tool(char *const args[])
{
    if (host_run(args) != 0)
        fatalf("%s failed\n", args[0]);
}

#ifdef _WIN32
static char build_directory[PATH_MAX];
static void cleanup_build_directory(void)
{
    if (!build_directory[0])
        return;
    char file[PATH_MAX + sizeof("/program.obj")];
    snprintf(file, sizeof(file), "%s/program.s", build_directory);
    remove(file);
    snprintf(file, sizeof(file), "%s/program.obj", build_directory);
    remove(file);
    host_remove_dir(build_directory);
    build_directory[0] = 0;
}
#endif

void build(struct compilation *job, char **sources, int source_count, char *output)
{
    const char *compiler_dir = job->compiler_dir;
    char assembly[PATH_MAX], object[PATH_MAX], runtime[PATH_MAX];
    if (!*output || *output == '-'
#ifndef _WIN32
        || !safe_output_name(output)
#endif
    )
        fatalf("unsafe output name '%s'\n", output);
#ifdef _WIN32
    host_temp_dir(build_directory);
    atexit(cleanup_build_directory);
    if (snprintf(assembly, sizeof(assembly), "%s/program.s", build_directory) >= (int)sizeof(assembly) ||
        snprintf(object, sizeof(object), "%s/program.obj", build_directory) >= (int)sizeof(object))
#else
    if (snprintf(assembly, sizeof(assembly), "%s.s", output) >= (int)sizeof(assembly) ||
        snprintf(object, sizeof(object), "%s.o", output) >= (int)sizeof(object))
#endif
        fatalf("output path too long\n");
    if (snprintf(runtime, sizeof(runtime), "%s/%s", compiler_dir,
                 WindowsTarget ? "kyoto-windows.obj" : "kyoto-runtime.o") >= (int)sizeof(runtime))
        fatalf("runtime path too long\n");
    FILE *runtime_file = fopen(runtime, "r");
    if (!runtime_file)
        fatalf("cannot read Kyoto runtime '%s': %s\n", runtime, strerror(errno));
    fclose(runtime_file);
    compile_files(job, sources, source_count, assembly);
    if (WindowsTarget)
    {
#if defined(KYOTO_MC) || defined(_WIN32)
        char imports[PATH_MAX], out_arg[PATH_MAX + 5];
        if (snprintf(imports, sizeof(imports), "%s/kyoto-kernel32.lib", compiler_dir) >= (int)sizeof(imports))
            fatalf("import library path too long\n");
        if (snprintf(out_arg, sizeof(out_arg), "/out:%s", output) >= (int)sizeof(out_arg))
            fatalf("output path too long\n");
        char *assembler = NULL, *linker = NULL;
#ifdef _WIN32
        char clang_path[PATH_MAX], linker_path[PATH_MAX];
        snprintf(clang_path, sizeof(clang_path), "%s/clang.exe", compiler_dir);
        snprintf(linker_path, sizeof(linker_path), "%s/lld.exe", compiler_dir);
        assembler = clang_path;
        linker = linker_path;
        run_build_tool((char *[]){assembler, "--target=x86_64-pc-windows-msvc", "-c", "-x", "assembler", assembly, "-o", object, NULL});
#else
        assembler = KYOTO_MC;
        linker = KYOTO_LLD;
        run_build_tool((char *[]){assembler, "-triple=x86_64-pc-windows-msvc", "-filetype=obj", assembly, "-o", object, NULL});
#endif
        run_build_tool((char *[]){linker,
#ifdef _WIN32
                                  "-flavor", "link",
#endif
                                  "/machine:x64", "/subsystem:console", "/entry:kyoto_start", "/nodefaultlib",
                                  "/opt:ref", out_arg, object, runtime, imports, NULL});
#endif
    }
    else
    {
        run_build_tool((char *[]){"as", assembly, "-o", object, NULL});
        run_build_tool((char *[]){"ld", "--gc-sections", "-e", "_start", object, runtime, "-o", output, NULL});
    }
#ifdef _WIN32
    cleanup_build_directory();
#else
    remove(assembly);
    remove(object);
#endif
}
