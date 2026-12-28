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
#include <dirent.h>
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
static char command_source[PATH_MAX];
static int TestMode, TestWorker, test_count, test_functions[NSYMBOLS];
static const char *test_names[NSYMBOLS];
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

static void source_module_name(const char *path, char *name, size_t size)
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

struct local_context
{
    struct symtable *locals;
    int first, function, offset, unsafe_depth, loop_depth, switch_depth, global_limit;
    const generic_method_scope *scope;
    const struct local_context *outer;
};

static const struct local_context *capture_scope;

static struct local_context suspend_locals(void)
{
    struct local_context context = {
        .first = Locls + 1, .function = Functionid, .offset = LocalOffset,
        .unsafe_depth = UnsafeDepth, .loop_depth = LoopDepth, .switch_depth = SwitchDepth,
        .global_limit = GlobalSymbolLimit, .scope = set_generic_method_scope(NULL),
        .outer = capture_scope,
    };
    size_t size = (NSYMBOLS - context.first) * sizeof(*Gsym);
    if (size)
    {
        context.locals = malloc(size);
        if (!context.locals)
            fatalf("out of memory while suspending function scope\n");
        memcpy(context.locals, Gsym + context.first, size);
        memset(Gsym + context.first, 0, size);
    }
    if (Locls < GlobalSymbolLimit)
        GlobalSymbolLimit = Locls;
    Locls = NSYMBOLS - 1;
    Functionid = -1;
    LocalOffset = UnsafeDepth = LoopDepth = SwitchDepth = 0;
    capture_scope = NULL;
    return context;
}

static void resume_locals(struct local_context context)
{
    freeloclsyms();
    if (context.locals)
    {
        memcpy(Gsym + context.first, context.locals, (NSYMBOLS - context.first) * sizeof(*Gsym));
        free(context.locals);
    }
    Locls = context.first - 1;
    Functionid = context.function;
    LocalOffset = context.offset;
    UnsafeDepth = context.unsafe_depth;
    LoopDepth = context.loop_depth;
    SwitchDepth = context.switch_depth;
    GlobalSymbolLimit = context.global_limit;
    set_generic_method_scope(context.scope);
    capture_scope = context.outer;
}

int resolve_name(const char *name)
{
    int id = findlocl((char *)name);
    if (id >= 0)
        return id;
    for (const struct local_context *scope = capture_scope; scope; scope = scope->outer)
        for (int i = scope->first; i < NSYMBOLS; i++)
        {
            const char *local = scope->locals[i - scope->first].name;
            if (local && !strcmp(local, name))
                fatalf("anonymous function cannot capture %s on line %d; pass it as an argument\n", name, Line);
        }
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
        if (!strcmp(name, "stringable"))
            return findglob("std__string__stringable");
        if (!strcmp(name, "panic_event"))
            return findglob("panic_event");
        if (!strcmp(name, "recover"))
            return findglob("std__string__recover");
        return -1;
    }
    if (!strcmp(name, "string"))
        return findglob("std__string__string");
    if (!strcmp(name, "stringable"))
        return findglob("std__string__stringable");
    if (!strcmp(name, "recover"))
        return findglob("std__string__recover");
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
    struct local_context context = suspend_locals();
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
        ast_node *tree = function_declaration(receiver, args, name, FUNCTION_COMPLETE);
        if (DiagnosticCount == diagnostics_before)
        {
            if (!CheckMode && !TreeMode && (receiver < 0 || !has_type_parameter(TYPE_STRUCT_BASE + receiver)))
                genAST(tree, NOREG, 0);
            result = tree->v.id;
        }
    }
    RecoveryPoint = previous;
    if (result < 0)
        rollback_globals(globals_before);
    source_model_restore(model_before);
    restore_function_source(caller, caller_input);
    strcpy(Text, caller_text);
    resume_locals(context);
    if (result < 0)
    {
        if (previous)
            longjmp(*previous, 1);
        exit(1);
    }
    return result;
}

ast_node *anonymous_function(void)
{
    struct local_context context = suspend_locals();
    capture_scope = &context;
    set_generic_method_scope(context.scope);
    int dependent = 0;
    if (context.scope)
        for (int i = 0; i < context.scope->count; i++)
            dependent |= has_type_parameter(context.scope->types[i]);

    int globals_before = Globs;
    source_model_mark model_before = source_model_save();
    jmp_buf recovery;
    jmp_buf *previous = RecoveryPoint;
    ast_node *volatile reference = NULL;
    RecoveryPoint = &recovery;
    if (!setjmp(recovery))
    {
        ast_node *tree = function_declaration(-1, NULL, NULL, FUNCTION_LITERAL);
        int id = tree->v.id;
        if (!CheckMode && !TreeMode && !dependent)
            genAST(tree, NOREG, 0);
        reference = make_typed_leaf(A_FUNREF, id,
                                    function_type(Gsym[id].param_types, Gsym[id].nparams, Gsym[id].type, 0));
        reference->span = tree->span;
    }
    RecoveryPoint = previous;
    resume_locals(context);
    if (!reference)
    {
        rollback_globals(globals_before);
        source_model_restore(model_before);
        if (previous)
            longjmp(*previous, 1);
        exit(1);
    }
    return reference;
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

static int is_test_name(const char *name)
{
    size_t length = strlen(name);
    return length >= 5 && !strcmp(name + length - 5, "_Test");
}

static void collect_test(int id)
{
    const struct symtable *function = &Gsym[id];
    const char *name = function->method_name ? function->method_name : function->name;
    if (!function->method_name && ModulePrefix[0])
        name += strlen(ModulePrefix) + 2;
    if (!is_test_name(name))
        return;
    if (function->generic_template || function->nparams != (function->method_owner != 0) ||
        (function->type != TYPE_VOID && function->type != TYPE_BOOL && function->type != TYPE_I64))
        fatalf("test %s must be concrete, take no arguments, and return void, bool, or i64\n", name);
    test_names[id] = name;
    test_functions[test_count++] = id;
}

enum { DEFERRED_GLOBAL = -3, NO_BODY = -4 };

static int is_function_declaration(void)
{
    return Token.token == T_FUNCTION || Token.token == T_UNSAFE || Token.token == T_PRIVATE;
}

static int compile_declaration(int declaration)
{
    int dump = TreeMode && !strcmp(SourcePath, command_source);
    int id = Globs;
    if (declaration == FUNCTION_SIGNATURE && is_function_declaration())
    {
        ast_node *signature = function_declaration(-1, NULL, NULL, FUNCTION_SIGNATURE);
        if (Token.token != T_LBRACE)
            fatalf("{ expected on line %d\n", Line);
        int depth = ScannerBraceDepth;
        while (Token.token != T_EOF && ScannerBraceDepth >= depth)
            scan(&Token);
        if (Token.token == T_RBRACE)
            scan(&Token);
        freeloclsyms();
        Functionid = -1;
        id = signature->v.id;
        free(signature);
        return id;
    }
    if (Token.token == T_STRUCT)
    {
        struct_declaration();
        if (dump)
            dump_declaration(id, "Struct");
        return NO_BODY;
    }
    if (Token.token == T_ENUM)
    {
        enum_declaration();
        if (dump)
            dump_declaration(id, "Enum");
        return NO_BODY;
    }
    if (Token.token == T_UNION)
    {
        union_declaration();
        if (dump)
            dump_declaration(id, "Union");
        return NO_BODY;
    }
    if (Token.token == T_INTERFACE)
    {
        interface_declaration();
        if (dump)
            dump_declaration(id, "Interface");
        return NO_BODY;
    }
    if (declaration == FUNCTION_SIGNATURE)
    {
        while (Token.token != T_EOF && (Token.token != T_SEMI || ScannerBraceDepth))
            scan(&Token);
        if (Token.token == T_SEMI)
            scan(&Token);
        return DEFERRED_GLOBAL;
    }
    if (declaration == DEFERRED_GLOBAL)
    {
        LocalOffset = global_init_offset;
        ast_node *initializer = var_declaration();
        global_init_offset = LocalOffset;
        LocalOffset = 0;
        if (dump)
        {
            dump_declaration(Globs - 1, "Global");
            dump_ast(initializer, 2);
        }
        if (initializer)
            global_initializers = global_initializers ? make_node(A_GLUE, global_initializers, NULL, initializer, 0) : initializer;
        return NO_BODY;
    }
    ast_node *tree = function_declaration(-1, NULL, NULL, declaration);
    if (dump)
        dump_ast(tree, 1);
    if (TestMode && !strcmp(SourcePath, command_source))
        collect_test(tree->v.id);
    if (!CheckMode && !TreeMode && !Gsym[tree->v.id].generic_template)
        genAST(tree, NOREG, 0);
    freeloclsyms();
    Functionid = -1;
    return NO_BODY;
}

static int declaration_start(int kind)
{
    return kind == T_FUNCTION || kind == T_STRUCT || kind == T_ENUM || kind == T_UNION || kind == T_INTERFACE || kind == T_UNSAFE || kind == T_PRIVATE || kind == T_BOOL ||
           kind == T_VAR || kind == T_VAL;
}

static int checked_declaration(int declaration)
{
    if (!CheckMode)
        return compile_declaration(declaration);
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
        int result = compile_declaration(declaration);
        RecoveryPoint = previous;
        return result;
    }
    rollback_globals(globals_before);
    end_generic_struct();
    set_generic_method_scope(NULL);
    source_model_restore(model_before);
    freeloclsyms();
    Functionid = -1;
    UnsafeDepth = 0;
    LoopDepth = SwitchDepth = 0;
    global_init_offset = offset_before;
    while (declaration == FUNCTION_SIGNATURE && Token.token != T_EOF)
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
    return NO_BODY;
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
        if (TreeMode && !strcmp(SourcePath, command_source))
            printf("  Import %s as %s @%d:%d\n", file, alias, import_start.line, import_start.column);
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
    struct pending_declaration
    {
        function_source source;
        char text[TEXTLEN + 1];
        int declaration;
    };
    struct pending_declaration *pending = NULL;
    size_t count = 0, capacity = 0;
    while (Token.token != T_EOF)
    {
        struct pending_declaration next = { .source = save_function_source() };
        strcpy(next.text, Text);
        next.declaration = checked_declaration(FUNCTION_SIGNATURE);
        if (next.declaration == NO_BODY)
            continue;
        if (count == capacity)
        {
            capacity = capacity ? capacity * 2 : 16;
            struct pending_declaration *items = realloc(pending, capacity * sizeof(*items));
            if (!items)
                fatalf("out of memory while recording declarations\n");
            pending = items;
        }
        pending[count++] = next;
    }
    for (size_t i = 0; i < count; i++)
    {
        restore_function_source(pending[i].source, Infile);
        strcpy(Text, pending[i].text);
        checked_declaration(pending[i].declaration);
    }
    free(pending);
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
    find_project(files[0], 1);
    find_stdlib();
    if (!CheckMode && !TreeMode)
    {
        if ((Outfile = fopen(assembly, "w")) == NULL)
            fatalf("unable to create '%s': %s\n", assembly, strerror(errno));
        genpreamble(TestMode ? "__kyoto_test_entry" : "main");
    }
    char standard_string[PATH_MAX];
    if (snprintf(standard_string, sizeof(standard_string), "%s/string.kyo", std_root) >= (int)sizeof(standard_string))
        fatalf("stdlib path too long\n");
    char canonical_string[PATH_MAX];
    if (!realpath(standard_string, canonical_string))
        fatalf("cannot locate %s: %s\n", standard_string, strerror(errno));
    compile_source(canonical_string, "std__string");
    // Built-in sum types use the ordinary union representation.
    int result = add_union("$result");
    add_generic_parameter(result, "T");
    add_generic_parameter(result, "E");
    add_union_variant(result, "ok", TYPE_PARAM_BASE);
    add_union_variant(result, "error", TYPE_PARAM_BASE + 1);
    int option = add_union("$option");
    add_generic_parameter(option, "T");
    add_union_variant(option, "none", TYPE_VOID);
    add_union_variant(option, "some", TYPE_PARAM_BASE);
    int event = add_struct("panic_event", "");
    int string_type = TYPE_STRUCT_BASE + findglob("std__string__string");
    add_field(event, "message", string_type, 0, (source_span){0});
    add_field(event, "stack_trace", string_type, 0, (source_span){0});
    add_field(event, "coroutine_id", TYPE_U64, 0, (source_span){0});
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
    if (!CheckMode && !TreeMode)
    {
        if (TestMode)
        {
            if (!test_count)
                fatalf("no _Test functions or methods in %s\n", files[0]);
            gen_test_entry(test_functions, test_count);
        }
        cgfuncpreamble("__kyoto_init_globals", global_init_offset, "__kyoto_init_globals");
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

#ifndef _WIN32
static int host_spawn(char *const args[], FILE *capture)
{
    pid_t child = fork();
    if (child < 0)
        fatalf("cannot start %s: %s\n", args[0], strerror(errno));
    if (child == 0)
    {
        if (capture && (dup2(fileno(capture), STDOUT_FILENO) < 0 ||
                        dup2(fileno(capture), STDERR_FILENO) < 0))
        {
            dprintf(fileno(capture), "cannot redirect test output: %s\n", strerror(errno));
            _exit(127);
        }
        if (capture && fileno(capture) > STDERR_FILENO)
            close(fileno(capture));
        execvp(args[0], args);
        fprintf(stderr, "cannot run %s: %s\n", args[0], strerror(errno));
        _exit(127);
    }
    int status;
    pid_t result;
    do
        result = waitpid(child, &status, 0);
    while (result < 0 && errno == EINTR);
    if (result < 0)
        fatalf("cannot wait for %s: %s\n", args[0], strerror(errno));
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static int host_run(char *const args[])
{
    return host_spawn(args, NULL);
}

static int host_run_captured(char *const args[], FILE *capture)
{
    return host_spawn(args, capture);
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
#ifdef _WIN32
    cleanup_build_directory();
#else
    remove(assembly);
    remove(object);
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
    build(source, 1, run_program);
    if (!TestMode)
        return host_run((char *[]){run_program, NULL}) != 0;

    init_test_output();
    int failed = 0;
    for (int i = 0; i < test_count; i++)
    {
        char index[16];
        snprintf(index, sizeof(index), "%d", i + 1);
        int status = run_captured((char *[]){run_program, index, NULL});
        if (status)
        {
            if (!failed && !TestWorker)
                print_test_summary(command_source, 1);
            failed = 1;
            printf("--- FAIL: %s:\n", test_names[test_functions[i]]);
            print_captured_output(status);
            fflush(stdout);
        }
    }
    if (!failed && !TestWorker)
        print_test_summary(command_source, 0);
    return failed;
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

struct test_files
{
    char **paths;
    size_t count, capacity;
};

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

static void collect_test_files(const char *directory, struct test_files *files)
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
                collect_test_files(path, files);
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
            collect_test_files(path, files);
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

static int is_test_directory(const char *argument, char *path)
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

static int run_project_tests(char *compiler, const char *directory)
{
    struct test_files files = {0};
    collect_test_files(directory, &files);
    if (!files.count)
        return 0;
    qsort(files.paths, files.count, sizeof(*files.paths), compare_test_paths);
    init_run_directory();
    init_test_output();
    int failed = 0;
    for (size_t i = 0; i < files.count; i++)
    {
        char *source = files.paths[i];
        if (!find_project(source, 0))
        {
            strcpy(project_root, directory);
            project_name[0] = '\0';
        }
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
    if (!executable_path(compiler_dir))
#else
    if (!realpath("/proc/self/exe", compiler_dir))
#endif
        fatalf("cannot locate compiler executable\n");
    parent_dir(compiler_dir);

    TreeMode = !strcmp(argv[1], "tree");
    TestMode = !strcmp(argv[1], "test");
    if (TreeMode || TestMode)
    {
        TestWorker = TestMode && argc == 4 && !strcmp(argv[2], "--module-worker");
        if (argc != 3 && !TestWorker)
            fatalf("usage: %s %s %s\n", argv[0], argv[1],
                   TestMode ? "<file.kyo | directory | directory/...>" : "<file.kyo>");
        char **source = &argv[TestWorker ? 3 : 2];
        if (TestMode && !TestWorker)
        {
            if (!is_test_directory(*source, command_source))
                return run_file(source);
            char compiler[PATH_MAX];
#ifdef _WIN32
            if (!executable_path(compiler))
#else
            if (!realpath("/proc/self/exe", compiler))
#endif
                fatalf("cannot locate compiler executable\n");
            return run_project_tests(compiler, command_source);
        }
        if (!realpath(*source, command_source))
            fatalf("unable to find source '%s': %s\n", *source, strerror(errno));
        if (TestMode)
            return run_file(source);
        fputs("Module ", stdout);
        json_string(command_source);
        putchar('\n');
        compile_files(source, 1, NULL);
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
        return run_file(&argv[2]);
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
