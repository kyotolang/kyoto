#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
static struct
{
    char path[TEXTLEN + 1];
    int state;
} modules[NSYMBOLS];
static int module_count;
static struct
{
    char alias[TEXTLEN + 1], prefix[TEXTLEN + 1];
} aliases[NSYMBOLS];
static int alias_count;
static int alias_base;
static char project_root[PATH_MAX], std_root[PATH_MAX], project_name[TEXTLEN + 1];
static ast_node *global_initializers;
static int global_init_offset;
static FILE *source_override_input;
static char source_override_path[PATH_MAX];

static void parent_dir(char *path)
{
    char *slash = strrchr(path, '/');
    if (!slash)
        fatalf("invalid absolute path: %s\n", path);
    if (slash == path)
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
        if (!strcmp(path, "/"))
            fatalf("no kyoto.mod found above '%s'\n", source);
        parent_dir(path);
    }
}

static void find_stdlib(void)
{
    char path[PATH_MAX], check[PATH_MAX];
    if (!realpath("/proc/self/exe", path))
        fatalf("cannot locate compiler executable\n");
    parent_dir(path);
    for (;;)
    {
        if (snprintf(check, sizeof(check), "%s/std/io.kyo", path) >= (int)sizeof(check))
            fatalf("stdlib path too long\n");
        struct stat info;
        if (stat(check, &info) == 0 && S_ISREG(info.st_mode))
        {
            strcpy(std_root, path);
            return;
        }
        if (!strcmp(path, "/"))
            fatalf("cannot find std/io.kyo near compiler\n");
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
    for (int i = alias_base; i < alias_count; i++)
        if (!strcmp(aliases[i].alias, alias))
        {
            char full[TEXTLEN + 1];
            if (snprintf(full, sizeof(full), "%s__%s", aliases[i].prefix, name) >= sizeof(full))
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
    ast_node *tree = function_declaration();
    if (!CheckMode)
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
    modules[slot].state = 1;
    FILE *saved_input = Infile;
    token saved_token = Token;
    scanner_state saved_scanner = scanner_save();
    const char *saved_path = SourcePath;
    char saved_text[TEXTLEN + 1], saved_prefix[TEXTLEN + 1];
    strcpy(saved_text, Text);
    strcpy(saved_prefix, ModulePrefix);
    int saved_aliases = alias_count, saved_base = alias_base;
    alias_base = alias_count;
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
            if (snprintf(alternate, sizeof(alternate), "%s%s", overlay, path) >= (int)sizeof(alternate))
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
        for (int i = alias_base; i < alias_count; i++)
            if (!strcmp(aliases[i].alias, alias))
                fatalf("duplicate import alias %s\n", alias);
        if (alias_count == NSYMBOLS)
            fatalf("too many import aliases\n");
        strcpy(aliases[alias_count].alias, alias);
        strcpy(aliases[alias_count++].prefix, prefix);
        char source[PATH_MAX], relative[TEXTLEN + 1];
        if (!strcmp(file, "std") || !strncmp(file, "std/", 4))
        {
            if (snprintf(source, sizeof(source), "%s/%s.kyo", std_root, file) >= (int)sizeof(source))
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
    if (Infile != source_override_input)
        fclose(Infile);
    modules[slot].state = 2;
    Infile = saved_input;
    Token = saved_token;
    scanner_restore(saved_scanner);
    SourcePath = saved_path;
    strcpy(Text, saved_text);
    strcpy(ModulePrefix, saved_prefix);
    alias_count = saved_aliases;
    alias_base = saved_base;
}

static void compile_files(char **files, int count, char *assembly)
{
    init();
    find_project(files[0]);
    if (!CheckMode)
    {
        if ((Outfile = fopen(assembly, "w")) == NULL)
            fatalf("unable to create '%s': %s\n", assembly, strerror(errno));
        genpreamble();
    }
    char standard_string[PATH_MAX];
    if (snprintf(standard_string, sizeof(standard_string), "%s/std/string.kyo", std_root) >= (int)sizeof(standard_string))
        fatalf("stdlib path too long\n");
    compile_source(standard_string, "std__string");
    for (int file = 0; file < count; file++)
    {
        char path[PATH_MAX];
        if (!realpath(files[file], path))
            fatalf("unable to find source '%s': %s\n", files[file], strerror(errno));
        compile_source(path, "");
    }
    if (!CheckMode)
    {
        cgfuncpreamble("__kyoto_init_globals", global_init_offset);
        genAST(global_initializers, NOREG, 0);
        cgfuncpostamble(TYPE_VOID);
        genpostamble();
        fclose(Outfile);
    }
}

static int safe_output_name(char *name)
{
    for (; *name; name++)
        if (!isalnum((unsigned char)*name) && !strchr("._/-", *name))
            return 0;
    return 1;
}

static void build(char **sources, int source_count, char *output)
{
    char assembly[TEXTLEN], object[TEXTLEN], runtime[TEXTLEN], command[PATH_MAX + TEXTLEN * 4];
    if (!safe_output_name(output))
        fatalf("unsafe output name '%s'\n", output);
    snprintf(assembly, sizeof(assembly), "%s.s", output);
    snprintf(object, sizeof(object), "%s.o", output);
    snprintf(runtime, sizeof(runtime), "%s.gc.o", output);
    compile_files(sources, source_count, assembly);
    snprintf(command, sizeof(command), "as %s -o %s && cc -std=c99 -ffreestanding -fno-builtin -fno-stack-protector -ffunction-sections -fdata-sections -c %s/src/runtime/gc.c -o %s && ld --gc-sections -e _start %s %s -o %s",
             assembly, object, std_root, runtime, object, runtime, output);
    if (system(command) != 0)
        fatalf("assembler or linker failed\n");
    remove(assembly);
    remove(object);
    remove(runtime);
}

static int load_stdin_source(const char *source)
{
    if (isatty(STDIN_FILENO))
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

int main(int argc, char **argv)
{
    if (argc < 2)
        fatalf("usage: %s build <file.kyo> [-o output] | run <file.kyo>\n", argv[0]);
    int symbols_mode = !strcmp(argv[1], "symbols");
    int query_mode = !strcmp(argv[1], "query");
    if (!strcmp(argv[1], "check") || symbols_mode || query_mode)
        CheckMode = 1;
    find_stdlib();

    if (!strcmp(argv[1], "lsp"))
    {
        if (argc != 2)
        {
            fprintf(stderr, "usage: %s lsp\n", argv[0]);
            return 2;
        }
        char script[PATH_MAX], compiler[PATH_MAX];
        if (snprintf(script, sizeof(script), "%s/editor/server.js", std_root) >= (int)sizeof(script))
            fatalf("editor service path too long\n");
        if (!realpath("/proc/self/exe", compiler))
            fatalf("cannot locate compiler executable\n");
        execlp("node", "node", script, compiler, (char *)NULL);
        fatalf("cannot start Node.js editor service: %s\n", strerror(errno));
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
        char *sources[argc], *output = "a.out";
        int source_count = 0;
        for (int i = 2; i < argc; i++)
        {
            if (!strcmp(argv[i], "-o"))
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
        build(sources, source_count, output);
        return 0;
    }

    if (!strcmp(argv[1], "run"))
    {
        if (argc != 3)
            fatalf("usage: %s run <file.kyo>\n", argv[0]);
        build(&argv[2], 1, ".kyoto-run");
        int status = system("./.kyoto-run");
        remove(".kyoto-run");
        return status != 0;
    }

    compile_files(&argv[1], argc - 1, "out.s");
    return 0;
}
