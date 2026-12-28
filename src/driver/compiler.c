#define _XOPEN_SOURCE 700
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "compiler.h"
#include "project.h"
#include "discovery.h"

#include <internal/global/global.h>
#include <internal/cg/codegen.h>
#include <internal/cg/cg.h>
#include <internal/parser/statement.h>
#include <internal/parser/match.h>
#include <internal/parser/module.h>
#include <internal/scanner/scanner.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

// Parser callbacks use the active compilation while processing imports and generic bodies.
static struct compilation *job;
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
static int test_functions[NSYMBOLS];
static ast_node *global_initializers;
static int global_init_offset;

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
        if (snprintf(full, sizeof(full), "%s__%s", ModulePrefix, name) >= (int)sizeof(full))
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
            if (snprintf(full, sizeof(full), "%s__%s", entry->prefix, name) >= (int)sizeof(full))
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
    return -1;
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
    job->test_names[job->test_count] = name;
    test_functions[job->test_count++] = id;
}

enum { DEFERRED_GLOBAL = -3, NO_BODY = -4 };

static int is_function_declaration(void)
{
    return Token.token == T_FUNCTION || Token.token == T_UNSAFE || Token.token == T_PRIVATE;
}

static int compile_declaration(int declaration)
{
    int dump = TreeMode && !strcmp(SourcePath, job->command_source);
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
    if (job->test_mode && !strcmp(SourcePath, job->command_source))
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
    if (job->source_override_input && !strcmp(path, job->source_override_path))
    {
        rewind(job->source_override_input);
        Infile = job->source_override_input;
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
        if (TreeMode && !strcmp(SourcePath, job->command_source))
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
        char canonical[PATH_MAX];
        resolve_module_path(file, canonical);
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
    if (Infile != job->source_override_input && Infile != modules[slot].generic_input)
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

void compile_files(struct compilation *request, char **files, int count, char *assembly)
{
    job = request;
    job->test_count = 0;
    scanner_reset();
    open_project(files[0], job->compiler_dir);
    if (!CheckMode && !TreeMode)
    {
        if ((Outfile = fopen(assembly, "w")) == NULL)
            fatalf("unable to create '%s': %s\n", assembly, strerror(errno));
        genpreamble(job->test_mode ? "__kyoto_test_entry" : "main");
    }
    char canonical_string[PATH_MAX];
    resolve_module_path("std/string", canonical_string);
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
        char prefix[TEXTLEN + 1];
        source_prefix(path, prefix);
        compile_source(path, prefix);
    }
    if (!CheckMode && !TreeMode)
    {
        if (job->test_mode)
        {
            if (!job->test_count)
                fatalf("no _Test functions or methods in %s\n", files[0]);
            gen_test_entry(test_functions, job->test_count);
        }
        cgfuncpreamble("__kyoto_init_globals", global_init_offset, "__kyoto_init_globals");
        genAST(global_initializers, NOREG, 0);
        cgfuncpostamble(TYPE_VOID);
        genpostamble();
        fclose(Outfile);
    }
    for (int i = 0; i < module_count; i++)
        if (modules[i].generic_input && modules[i].generic_input != job->source_override_input)
            fclose(modules[i].generic_input);
}
