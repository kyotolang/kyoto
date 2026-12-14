#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "windows_host.h"
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <internal/global/global.h>
#include <internal/cg/codegen.h>
#include <internal/cg/cg.h>
#include <internal/parser/statement.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/editor/query.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static void init(void) { scanner_reset(); }

char ModulePrefix[TEXTLEN + 1];
struct module_alias
{
    char name[TEXTLEN + 1], prefix[TEXTLEN + 1];
    struct module_alias *next;
};

static struct
{
    char path[PATH_MAX], prefix[TEXTLEN + 1];
    struct module_alias *aliases;
    FILE *generic_input;
    int state;
} modules[NSYMBOLS];
static int module_count;
static int current_module = -1;
static function_source generic_sources[NSYMBOLS];
static char project_root[PATH_MAX], std_root[PATH_MAX], compiler_dir[PATH_MAX], project_name[TEXTLEN + 1];
static ast_node *global_initializers;
static int global_init_offset;
static FILE *source_override_input;
static char source_override_path[PATH_MAX];

static int path_root(const char *path)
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

static void parent_dir(char *path)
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

static void find_project(const char *source)
{
    char path[PATH_MAX], manifest[PATH_MAX], word[TEXTLEN + 1], end;
    if (!realpath(source, path))
        fatalf("unable to find source '%s': %s\n", source, strerror(errno));
    parent_dir(path);
    for (;;)
    {
        if (snprintf(manifest, sizeof(manifest), "%s/kyoto.mod", path) >= (int)sizeof(manifest))
            fatalf("project path too long\n");
        FILE *file = fopen(manifest, "r");
        if (file)
        {
            if (fscanf(file, " module %512[a-zA-Z0-9_] %c", word, &end) != 2 || end != ';' ||
                !(isalpha((unsigned char)word[0]) || word[0] == '_'))
                fatalf("invalid kyoto.mod: expected 'module name;'\n");
            fclose(file);
            strcpy(project_root, path);
            strcpy(project_name, word);
            return;
        }
        if (path_root(path))
            fatalf("no kyoto.mod found above '%s'\n", source);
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

static void find_stdlib(void)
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

int resolve_name(const char *name)
{
    int id = findlocl((char *)name);
    if (id >= 0)
        return id;
    if (ModulePrefix[0])
    {
        char full[TEXTLEN + 1];
        if (snprintf(full, sizeof(full), "%s__%s", ModulePrefix, name) >= sizeof(full))
            fatalf("name too long\n");
        int module_id = findglob(full);
        if (module_id >= 0)
            return module_id;
        if (!strcmp(name, "string"))
            return findglob("std__string__string");
        return -1;
    }
    if (!strcmp(name, "string"))
        return findglob("std__string__string");
    return findglob((char *)name);
}

int resolve_qualified(const char *alias, const char *name, source_span span)
{
    for (const struct module_alias *entry = modules[current_module].aliases; entry; entry = entry->next)
        if (!strcmp(entry->name, alias))
        {
            char full[TEXTLEN + 1];
            if (snprintf(full, sizeof(full), "%s__%s", entry->prefix, name) >= sizeof(full))
                fatalf("name too long\n");
            int id = findglob(full);
            if (id < 0)
            {
                diagnostic_at(span);
                fatalf("unknown symbol %s::%s\n", alias, name);
            }
            return id;
        }
    diagnostic_at(span);
    fatalf("unknown import alias %s\n", alias);
}

function_source save_function_source(void)
{
    function_source source = { .module = current_module, .first_token = Token, .scanner = scanner_save() };
    if (fgetpos(Infile, &source.position))
        fatalf("cannot save function source position\n");
    return source;
}

void remember_generic_function(int function, function_source source)
{
    generic_sources[function] = source;
    modules[current_module].generic_input = Infile;
}

static void restore_function_source(function_source source, FILE *input)
{
    current_module = source.module;
    Infile = input;
    if (fsetpos(Infile, &source.position))
        fatalf("cannot restore function source position\n");
    Token = source.first_token;
    scanner_restore(source.scanner);
    SourcePath = modules[current_module].path;
    strcpy(ModulePrefix, modules[current_module].prefix);
}

static int specialize_function(int function, int receiver, const int *args, const char *name)
{
    // Parse the function with concrete types while the caller's parser state is suspended.
    function_source caller = save_function_source();
    FILE *caller_input = Infile;
    char caller_text[TEXTLEN + 1];
    strcpy(caller_text, Text);
    int caller_function = Functionid, caller_offset = LocalOffset, caller_locals = Locls;
    int caller_unsafe = UnsafeDepth, caller_loop = LoopDepth;
    int caller_global_limit = GlobalSymbolLimit;
    int local_count = NSYMBOLS - 1 - caller_locals;
    size_t locals_size = (size_t)local_count * sizeof(*Gsym);
    struct symtable *locals = local_count ? malloc(locals_size) : NULL;
    if (local_count)
    {
        if (!locals)
            fatalf("out of memory while specializing function\n");
        memcpy(locals, Gsym + caller_locals + 1, locals_size);
        memset(Gsym + caller_locals + 1, 0, locals_size);
    }
    Locls = NSYMBOLS - 1;
    if (caller_locals < GlobalSymbolLimit)
        GlobalSymbolLimit = caller_locals;
    Functionid = -1;
    LocalOffset = UnsafeDepth = LoopDepth = 0;
    const generic_method_scope *caller_scope = set_generic_method_scope(NULL);
    function_source source = generic_sources[function];
    source_model_mark model_before = source_model_save();
    int globals_before = Globs, diagnostics_before = DiagnosticCount;
    jmp_buf recovery;
    jmp_buf *previous = RecoveryPoint;
    volatile int result = -1;
    RecoveryPoint = &recovery;
    if (!setjmp(recovery))
    {
        restore_function_source(source, modules[source.module].generic_input);
        ast_node *tree = function_declaration(receiver, args, name);
        if (DiagnosticCount == diagnostics_before)
        {
            if (!CheckMode && (receiver < 0 || !has_type_parameter(TYPE_STRUCT_BASE + receiver)))
                genAST(tree, NOREG, 0);
            result = tree->v.id;
        }
    }
    RecoveryPoint = previous;
    freeloclsyms();
    if (result < 0)
        rollback_globals(globals_before);
    source_model_restore(model_before);
    restore_function_source(caller, caller_input);
    strcpy(Text, caller_text);
    set_generic_method_scope(caller_scope);
    Locls = caller_locals;
    GlobalSymbolLimit = caller_global_limit;
    Functionid = caller_function;
    LocalOffset = caller_offset;
    UnsafeDepth = caller_unsafe;
    LoopDepth = caller_loop;
    if (local_count)
    {
        memcpy(Gsym + caller_locals + 1, locals, locals_size);
        free(locals);
    }
    if (result < 0)
    {
        if (previous)
            longjmp(*previous, 1);
        exit(1);
    }
    return result;
}

int specialize_generic_method(int method, int receiver)
{
    return specialize_function(method, receiver, NULL, NULL);
}

int specialize_generic_function(int function, const int *args)
{
    char name[TEXTLEN + 1];
    int length = snprintf(name, sizeof(name), "%s$inst", Gsym[function].name);
    if (length < 0 || length >= (int)sizeof(name))
        fatalf("generic function instance name too long\n");
    for (int i = 0; i < Gsym[function].type_params; i++)
    {
        int added = snprintf(name + length, sizeof(name) - length, "_%d", args[i]);
        if (added < 0 || added >= (int)sizeof(name) - length)
            fatalf("generic function instance name too long\n");
        length += added;
    }
    int existing = findglob(name);
    if (existing >= 0)
        return existing;
    return specialize_function(function, -1, args, name);
}

static void compile_declaration(void)
{
    if (Token.token == T_STRUCT)
    {
        struct_declaration();
        return;
    }
    if (Token.token == T_ENUM)
    {
        enum_declaration();
        return;
    }
    if (Token.token == T_UNION)
    {
        union_declaration();
        return;
    }
    if (Token.token == T_INTERFACE)
    {
        interface_declaration();
        return;
    }
    if (Token.token != T_FUNCTION && Token.token != T_UNSAFE && Token.token != T_PRIVATE)
    {
        LocalOffset = global_init_offset;
        ast_node *initializer = var_declaration();
        global_init_offset = LocalOffset;
        LocalOffset = 0;
        if (initializer)
            global_initializers = global_initializers ? make_node(A_GLUE, global_initializers, NULL, initializer, 0) : initializer;
        return;
    }
    ast_node *tree = function_declaration(-1, NULL, NULL);
    if (!CheckMode && !Gsym[tree->v.id].generic_template)
        genAST(tree, NOREG, 0);
    freeloclsyms();
    Functionid = -1;
}

static int declaration_start(int kind)
{
    return kind == T_FUNCTION || kind == T_STRUCT || kind == T_ENUM || kind == T_UNION || kind == T_INTERFACE || kind == T_UNSAFE || kind == T_PRIVATE || kind == T_BOOL ||
           kind == T_VAR || kind == T_VAL;
}

static void checked_declaration(void)
{
    if (!CheckMode)
    {
        compile_declaration();
        return;
    }
    int globals_before = Globs, offset_before = global_init_offset;
    source_model_mark model_before = source_model_save();
    size_t start = Token.span.start.offset;
    jmp_buf recovery;
    jmp_buf *previous = RecoveryPoint;
    volatile int recovering = 0;
    RecoveryPoint = &recovery;
    if (setjmp(recovery))
        recovering = 1;
    if (!recovering)
    {
        compile_declaration();
        RecoveryPoint = previous;
        return;
    }
    rollback_globals(globals_before);
    end_generic_struct();
    set_generic_method_scope(NULL);
    source_model_restore(model_before);
    freeloclsyms();
    Functionid = -1;
    UnsafeDepth = 0;
    LoopDepth = 0;
    global_init_offset = offset_before;
    while (Token.token != T_EOF)
    {
        if (ScannerBraceDepth == 0)
        {
            if (Token.token == T_SEMI || Token.token == T_RBRACE)
            {
                scan(&Token);
                break;
            }
            if (Token.span.start.offset > start && declaration_start(Token.token))
                break;
        }
        scan(&Token);
    }
    RecoveryPoint = previous;
}

void compile_source(const char *path, const char *module)
{
    for (int i = 0; i < module_count; i++)
        if (!strcmp(modules[i].path, path))
        {
            if (modules[i].state == 1)
                fatalf("cyclic import: %s\n", path);
            return;
        }
    if (module_count == NSYMBOLS)
        fatalf("too many imports\n");
    int slot = module_count++;
    snprintf(modules[slot].path, sizeof(modules[slot].path), "%s", path);
    snprintf(modules[slot].prefix, sizeof(modules[slot].prefix), "%s", module);
    modules[slot].state = 1;
    FILE *saved_input = Infile;
    token saved_token = Token;
    scanner_state saved_scanner = scanner_save();
    const char *saved_path = SourcePath;
    char saved_text[TEXTLEN + 1], saved_prefix[TEXTLEN + 1];
    strcpy(saved_text, Text);
    strcpy(saved_prefix, ModulePrefix);
    int saved_module = current_module;
    current_module = slot;
    if (source_override_input && !strcmp(path, source_override_path))
    {
        rewind(source_override_input);
        Infile = source_override_input;
    }
    else
    {
        const char *overlay = CheckMode ? getenv("KYOTO_SOURCE_OVERLAY") : NULL;
        Infile = NULL;
        if (overlay)
        {
            char alternate[PATH_MAX * 2];
#ifdef _WIN32
            char key[PATH_MAX];
            strcpy(key, path);
            if (key[1] == ':')
                key[1] = '/';
            if (snprintf(alternate, sizeof(alternate), "%s/%s", overlay, key) >= (int)sizeof(alternate))
#else
            if (snprintf(alternate, sizeof(alternate), "%s%s", overlay, path) >= (int)sizeof(alternate))
#endif
                fatalf("source overlay path too long\n");
            Infile = fopen(alternate, "r");
        }
        if (!Infile)
            Infile = fopen(path, "r");
        if (!Infile)
            fatalf("unable to open module '%s': %s\n", path, strerror(errno));
    }
    scanner_reset();
    SourcePath = modules[slot].path;
    snprintf(ModulePrefix, sizeof(ModulePrefix), "%s", module);
    scan(&Token);
    while (Token.token == T_IMPORT)
    {
        source_pos import_start = Token.span.start;
        scan(&Token);
        char prefix[TEXTLEN + 1] = "", file[TEXTLEN + 1] = "";
        char alias[TEXTLEN + 1];
        if (Token.token != T_IDENT && Token.token != T_UNSAFE)
            fatalf("module name expected on line %d\n", Line);
        for (;;)
        {
            size_t n = strlen(prefix), len = strlen(Text);
            if (n + len + 2 >= sizeof(prefix))
                fatalf("module path too long\n");
            if (n)
                strcat(prefix, "__");
            strcat(prefix, Text);
            strcpy(alias, Text);
            if (strlen(file) + len + 5 >= sizeof(file))
                fatalf("module path too long\n");
            if (file[0])
                strcat(file, "/");
            strcat(file, Text);
            scan(&Token);
            if (Token.token != T_SCOPE)
                break;
            source_span scope_span = Token.span;
            scan(&Token);
            if (Token.span.start.line > scope_span.end.line + 1)
            {
                diagnostic_at(scope_span);
                fatalf("module name expected after :: on line %d\n", scope_span.start.line);
            }
            if (Token.token != T_IDENT && Token.token != T_UNSAFE)
                fatalf("module name expected after ::\n");
        }
        if (Token.token == T_AS)
        {
            scan(&Token);
            if (Token.token != T_IDENT)
                fatalf("alias expected after as\n");
            strcpy(alias, Text);
            scan(&Token);
        }
        match_semi();
        declare_import(alias, prefix, (source_span){import_start, ScannerPreviousEnd});
        for (struct module_alias *entry = modules[slot].aliases; entry; entry = entry->next)
            if (!strcmp(entry->name, alias))
                fatalf("duplicate import alias %s\n", alias);
        struct module_alias *entry = malloc(sizeof(*entry));
        if (!entry)
            fatalf("out of memory while recording import alias\n");
        strcpy(entry->name, alias);
        strcpy(entry->prefix, prefix);
        entry->next = modules[slot].aliases;
        modules[slot].aliases = entry;
        char source[PATH_MAX], relative[TEXTLEN + 1];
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
            strcpy(relative, file + n + 1);
            if (snprintf(source, sizeof(source), "%s/%s.kyo", project_root, relative) >= (int)sizeof(source))
                fatalf("import path too long\n");
        }
        char canonical[PATH_MAX];
        if (!realpath(source, canonical))
            fatalf("module '%s' not found: %s\n", file, strerror(errno));
        fpos_t position;
        if (fgetpos(Infile, &position))
            fatalf("cannot save source position\n");
        token current = Token;
        scanner_state position_state = scanner_save();
        const char *current_path = SourcePath;
        char text[TEXTLEN + 1];
        strcpy(text, Text);
        compile_source(canonical, prefix);
        if (fsetpos(Infile, &position))
            fatalf("cannot restore source position\n");
        Token = current;
        scanner_restore(position_state);
        SourcePath = current_path;
        strcpy(Text, text);
        strcpy(ModulePrefix, module);
    }
    while (Token.token != T_EOF)
    {
        checked_declaration();
    }
    if (Infile != source_override_input && Infile != modules[slot].generic_input)
        fclose(Infile);
    modules[slot].state = 2;
    Infile = saved_input;
    Token = saved_token;
    scanner_restore(saved_scanner);
    SourcePath = saved_path;
    strcpy(Text, saved_text);
    strcpy(ModulePrefix, saved_prefix);
    current_module = saved_module;
}

static void compile_files(char **files, int count, char *assembly)
{
    init();
    find_project(files[0]);
    find_stdlib();
    if (!CheckMode)
    {
        if ((Outfile = fopen(assembly, "w")) == NULL)
            fatalf("unable to create '%s': %s\n", assembly, strerror(errno));
        genpreamble();
    }
    char standard_string[PATH_MAX];
    if (snprintf(standard_string, sizeof(standard_string), "%s/string.kyo", std_root) >= (int)sizeof(standard_string))
        fatalf("stdlib path too long\n");
    char canonical_string[PATH_MAX];
    if (!realpath(standard_string, canonical_string))
        fatalf("cannot locate %s: %s\n", standard_string, strerror(errno));
    compile_source(canonical_string, "std__string");
    for (int file = 0; file < count; file++)
    {
        char path[PATH_MAX];
        if (!realpath(files[file], path))
            fatalf("unable to find source '%s': %s\n", files[file], strerror(errno));
        char prefix[TEXTLEN + 1] = "";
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
                if (length + 2 >= sizeof(prefix))
                    fatalf("standard library module name too long\n");
                prefix[length++] = path[i] == '/' ? '_' : path[i];
                if (path[i] == '/')
                    prefix[length++] = '_';
            }
            prefix[length] = 0;
        }
        compile_source(path, prefix);
    }
    if (!CheckMode)
    {
        cgfuncpreamble("__kyoto_init_globals", global_init_offset);
        genAST(global_initializers, NOREG, 0);
        cgfuncpostamble(TYPE_VOID);
        genpostamble();
        fclose(Outfile);
    }
    for (int i = 0; i < module_count; i++)
        if (modules[i].generic_input && modules[i].generic_input != source_override_input)
            fclose(modules[i].generic_input);
}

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
#ifdef _WIN32
    if (host_run(args) != 0)
        fatalf("%s failed\n", args[0]);
#else
    pid_t child = fork();
    if (child < 0)
        fatalf("cannot start %s: %s\n", args[0], strerror(errno));
    if (child == 0)
    {
        execvp(args[0], args);
        fprintf(stderr, "cannot run %s: %s\n", args[0], strerror(errno));
        _exit(127);
    }
    int status;
    pid_t result;
    do
        result = waitpid(child, &status, 0);
    while (result < 0 && errno == EINTR);
    if (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status))
        fatalf("%s failed\n", args[0]);
#endif
}

static void build(char **sources, int source_count, char *output)
{
    char assembly[PATH_MAX], object[PATH_MAX], runtime[PATH_MAX];
    if (!*output || *output == '-'
#ifndef _WIN32
        || !safe_output_name(output)
#endif
    )
        fatalf("unsafe output name '%s'\n", output);
#ifdef _WIN32
    char temporary[PATH_MAX];
    host_temp_dir(temporary);
    if (snprintf(assembly, sizeof(assembly), "%s/program.s", temporary) >= (int)sizeof(assembly) ||
        snprintf(object, sizeof(object), "%s/program.obj", temporary) >= (int)sizeof(object))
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
    compile_files(sources, source_count, assembly);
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
    remove(assembly);
    remove(object);
#ifdef _WIN32
    host_remove_dir(temporary);
#endif
}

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
    if (!realpath(source, source_override_path))
        fatalf("unable to find source '%s': %s\n", source, strerror(errno));
    source_override_input = tmpfile();
    if (!source_override_input)
        fatalf("cannot create temporary source: %s\n", strerror(errno));
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), stdin)) != 0)
        if (fwrite(buffer, 1, count, source_override_input) != count)
            fatalf("cannot write temporary source\n");
    if (ferror(stdin))
        fatalf("cannot read standard input\n");
    rewind(source_override_input);
    return 0;
}

static int positive_number(const char *text_value)
{
    char *end;
    long value = strtol(text_value, &end, 10);
    return *text_value && !*end && value > 0 && value <= INT_MAX ? (int)value : 0;
}

static int kyoto_main(int argc, char **argv)
{
    if (argc < 2)
        fatalf("usage: %s build <file.kyo> [-o output] | run <file.kyo>\n", argv[0]);
    int symbols_mode = !strcmp(argv[1], "symbols");
    int query_mode = !strcmp(argv[1], "query");
    if (!strcmp(argv[1], "check") || symbols_mode || query_mode)
        CheckMode = 1;
#ifdef _WIN32
    WindowsTarget = 1;
    _setmode(_fileno(stdout), _O_BINARY);
    if (!executable_path(compiler_dir))
#else
    if (!realpath("/proc/self/exe", compiler_dir))
#endif
        fatalf("cannot locate compiler executable\n");
    parent_dir(compiler_dir);

    if (!strcmp(argv[1], "lsp"))
    {
        if (argc != 2)
        {
            fprintf(stderr, "usage: %s lsp\n", argv[0]);
            return 2;
        }
        char script[PATH_MAX], compiler[PATH_MAX];
        char directory[PATH_MAX];
        strcpy(directory, compiler_dir);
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
            compile_files(&source, 1, NULL);
        RecoveryPoint = NULL;
        FILE *input = source_override_input ? source_override_input : fopen(path, "r");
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
        compile_files(&source, 1, NULL);
        if (symbols_mode)
            emit_source_model();
        if (source_override_input)
            fclose(source_override_input);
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
        build(sources, source_count, output ? output : WindowsTarget ? "a.exe" : "a.out");
        return 0;
    }

    if (!strcmp(argv[1], "run"))
    {
        if (argc != 3)
            fatalf("usage: %s run <file.kyo>\n", argv[0]);
#ifdef _WIN32
        char temporary[PATH_MAX], program[PATH_MAX];
        host_temp_dir(temporary);
        if (snprintf(program, sizeof(program), "%s/run.exe", temporary) >= (int)sizeof(program))
            fatalf("temporary executable path too long\n");
        build(&argv[2], 1, program);
        int status = host_run((char *[]){program, NULL});
        remove(program);
        host_remove_dir(temporary);
#else
        build(&argv[2], 1, ".kyoto-run");
        int status = system("./.kyoto-run");
        remove(".kyoto-run");
#endif
        return status != 0;
    }

    compile_files(&argv[1], argc - 1, "out.s");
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
