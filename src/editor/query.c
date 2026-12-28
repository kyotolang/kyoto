#include <internal/editor/query.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static int query_results;

static int same_path(const char *left, const char *right)
{
    return left && right && !strcmp(left, right);
}

static int contains(source_location location, const char *path, size_t offset)
{
    return same_path(location.path, path) &&
           location.span.start.offset <= offset && offset < location.span.end.offset;
}

static int identifier_byte(int c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static int cursor_prefix(FILE *input, int line, int column, size_t *offset,
                         char prefix[TEXTLEN + 1])
{
    int current_line = 1, current_column = 1, c;
    size_t length = 0;
    *offset = 0;
    prefix[0] = 0;
    rewind(input);
    while (current_line < line || current_column < column)
    {
        c = fgetc(input);
        if (c == EOF)
            return 0;
        (*offset)++;
        if (c == '\n')
        {
            current_line++;
            current_column = 1;
            length = 0;
        }
        else
        {
            current_column++;
            if (length == TEXTLEN)
            {
                memmove(prefix, prefix + 1, --length);
            }
            prefix[length++] = (char)c;
        }
        prefix[length] = 0;
    }
    return 1;
}

static const source_symbol *declaration_for(source_location location)
{
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (same_path(item->location.path, location.path) &&
            item->location.span.start.offset == location.span.start.offset &&
            item->location.span.end.offset == location.span.end.offset)
            return item;
    }
    return NULL;
}

static const source_symbol *symbol_at(const char *path, size_t offset)
{
    for (size_t i = 0; i < source_reference_count(); i++)
    {
        const source_reference *item = source_reference_at(i);
        if (contains(item->usage, path, offset))
            return declaration_for(item->declaration);
    }
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (contains(item->location, path, offset))
            return item;
    }
    return NULL;
}

static const char *kind_name(int kind)
{
    switch (kind)
    {
    case S_FUNC:
        return "function";
    case S_STRUCT:
        return "struct";
    case S_FIELD:
        return "field";
    default:
        return "variable";
    }
}

static void emit_symbol(const source_symbol *item, const char *kind, const char *label)
{
    query_results++;
    fputs("{\"kind\":", stdout);
    json_string(kind);
    fputs(",\"label\":", stdout);
    json_string(label);
    fputs(",\"symbol\":", stdout);
    json_string(kind_name(item->stype));
    fputs(",\"type\":", stdout);
    json_string(item->stype == S_STRUCT ? "struct" : type_name(item->type));
    printf(",\"unsafe\":%s,\"private\":%s,\"definition\":",
           item->unsafe_fn ? "true" : "false", item->is_private ? "true" : "false");
    emit_source_location(item->location);
    if (item->stype == S_FUNC)
    {
        fputs(",\"parameters\":[", stdout);
        int first = 1;
        for (size_t i = 0; i < source_declaration_count(); i++)
        {
            const source_symbol *param = source_declaration_at(i);
            if (param->symbol_class != C_PARAM || param->owner_function != item->symbol_id ||
                !same_path(param->location.path, item->location.path))
                continue;
            if (!first)
                putchar(',');
            first = 0;
            fputs("{\"name\":", stdout);
            json_string(param->label);
            fputs(",\"type\":", stdout);
            json_string(type_name(param->type));
            putchar('}');
        }
        putchar(']');
    }
    fputs("}\n", stdout);
}

static int current_function(const char *path, size_t offset)
{
    int result = -1;
    size_t latest = 0;
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (item->stype == S_FUNC && same_path(item->location.path, path) &&
            item->location.span.start.offset <= offset && item->body_end >= offset &&
            item->location.span.start.offset >= latest)
        {
            result = item->symbol_id;
            latest = item->location.span.start.offset;
        }
    }
    return result;
}

static int matches(const char *name, const char *fragment)
{
    return !strncmp(name, fragment, strlen(fragment));
}

static void complete_alias(const char *path, const char *alias, const char *fragment)
{
    for (size_t i = 0; i < source_import_count(); i++)
    {
        const source_import *import = source_import_at(i);
        if (!same_path(import->location.path, path) || strcmp(import->alias, alias))
            continue;
        size_t length = strlen(import->prefix);
        for (size_t j = 0; j < source_declaration_count(); j++)
        {
            const source_symbol *item = source_declaration_at(j);
            if (item->owner_function != -1 || item->stype == S_FIELD ||
                strncmp(item->name, import->prefix, length) ||
                strncmp(item->name + length, "__", 2))
                continue;
            if (!strcmp(item->name + length + 2, item->label) && matches(item->label, fragment))
                emit_symbol(item, "completion", item->label);
        }
    }
}

static void complete_fields(const char *path, size_t offset, const char *base,
                            const char *fragment)
{
    int owner = current_function(path, offset);
    const source_symbol *value = NULL;
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (item->stype != S_VAR || !same_path(item->location.path, path) ||
            item->location.span.start.offset > offset || strcmp(item->name, base) ||
            (item->owner_function != owner && item->owner_function != -1))
            continue;
        if (!value || item->location.span.start.offset > value->location.span.start.offset)
            value = item;
    }
    if (!value || value->type < TYPE_STRUCT_BASE)
        return;
    int struct_id = value->type - TYPE_STRUCT_BASE;
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (item->stype == S_FIELD && item->owner_struct == struct_id &&
            matches(item->name, fragment) &&
            (!item->is_private || same_path(item->location.path, path)))
            emit_symbol(item, "completion", item->name);
    }
}

static void complete_names(const char *path, size_t offset, const char *fragment)
{
    int owner = current_function(path, offset);
    for (size_t i = 0; i < source_declaration_count(); i++)
    {
        const source_symbol *item = source_declaration_at(i);
        if (!same_path(item->location.path, path) || item->stype == S_FIELD ||
            item->location.span.start.offset > offset ||
            (item->owner_function != -1 && item->owner_function != owner))
            continue;
        const char *label = item->label;
        if (matches(label, fragment))
            emit_symbol(item, "completion", label);
    }
    for (size_t i = 0; i < source_import_count(); i++)
    {
        const source_import *item = source_import_at(i);
        if (same_path(item->location.path, path) && matches(item->alias, fragment))
        {
            query_results++;
            fputs("{\"kind\":\"completion\",\"label\":", stdout);
            json_string(item->alias);
            fputs(",\"symbol\":\"module\"}\n", stdout);
        }
    }
    const char *top_level[] = {"function", "struct", "var", "val", "unsafe", "import"};
    const char *in_function[] = {"var", "val", "return", "if", "switch", "case", "default", "while", "for", "unsafe"};
    const char **keywords = owner == -1 ? top_level : in_function;
    size_t count = owner == -1 ? sizeof(top_level) / sizeof(*top_level) : sizeof(in_function) / sizeof(*in_function);
    for (size_t i = 0; i < count; i++)
        if (matches(keywords[i], fragment))
        {
            query_results++;
            fputs("{\"kind\":\"completion\",\"label\":", stdout);
            json_string(keywords[i]);
            fputs(",\"symbol\":\"keyword\"}\n", stdout);
        }
}

int query_source(FILE *input, const char *path, const char *action, int line, int column)
{
    size_t offset, length, start;
    char prefix[TEXTLEN + 1], base[TEXTLEN + 1];
    if (!cursor_prefix(input, line, column, &offset, prefix))
    {
        fprintf(stderr, "cursor position is outside the source\n");
        return 2;
    }
    query_results = 0;
    if (!strcmp(action, "definition") || !strcmp(action, "hover"))
    {
        const source_symbol *item = symbol_at(path, offset);
        if (!item)
        {
            fputs("{\"kind\":\"no_result\",\"query\":", stdout);
            json_string(action);
            fputs("}\n", stdout);
            return 0;
        }
        if (!strcmp(action, "definition"))
        {
            fputs("{\"kind\":\"definition\",\"location\":", stdout);
            emit_source_location(item->location);
            fputs("}\n", stdout);
        }
        else
            emit_symbol(item, "hover", item->label);
        return 0;
    }
    length = strlen(prefix);
    start = length;
    while (start && identifier_byte(prefix[start - 1]))
        start--;
    const char *fragment = prefix + start;
    if (start >= 2 && prefix[start - 1] == ':' && prefix[start - 2] == ':')
    {
        size_t end = start - 2, begin = end;
        while (begin && identifier_byte(prefix[begin - 1]))
            begin--;
        memcpy(base, prefix + begin, end - begin);
        base[end - begin] = 0;
        complete_alias(path, base, fragment);
    }
    else if (start && prefix[start - 1] == '.')
    {
        size_t end = start - 1, begin = end;
        while (begin && identifier_byte(prefix[begin - 1]))
            begin--;
        memcpy(base, prefix + begin, end - begin);
        base[end - begin] = 0;
        complete_fields(path, offset, base, fragment);
    }
    else
        complete_names(path, offset, fragment);
    if (!query_results)
    {
        fputs("{\"kind\":\"no_result\",\"query\":\"complete\"}\n", stdout);
    }
    return 0;
}
