#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/scanner/scanner.h>

static void expect(token t, int kind, int line, int column, int end_line, int end_column)
{
    assert(t.token == kind);
    assert(t.span.start.line == line && t.span.start.column == column);
    assert(t.span.end.line == end_line && t.span.end.column == end_column);
}

int main(void)
{
    const char *source = "// c\n  val x = \"a\\n\";\n/* q */x/2::y";
    Infile = tmpfile();
    assert(Infile);
    assert(fwrite(source, 1, strlen(source), Infile) == strlen(source));
    rewind(Infile);
    scanner_reset();
    token t;
    scan(&t);
    expect(t, T_VAL, 2, 3, 2, 6);

    fpos_t position;
    assert(fgetpos(Infile, &position) == 0);
    scanner_state state = scanner_save();
    scan(&t);
    expect(t, T_IDENT, 2, 7, 2, 8);
    assert(fsetpos(Infile, &position) == 0);
    scanner_restore(state);
    scan(&t);
    expect(t, T_IDENT, 2, 7, 2, 8);

    scan(&t);
    expect(t, T_ASSIGN, 2, 9, 2, 10);
    scan(&t);
    expect(t, T_STRING, 2, 11, 2, 16);
    scan(&t);
    expect(t, T_SEMI, 2, 16, 2, 17);
    scan(&t);
    expect(t, T_IDENT, 3, 8, 3, 9);
    scan(&t);
    expect(t, T_SLASH, 3, 9, 3, 10);
    scan(&t);
    expect(t, T_INTLIT, 3, 10, 3, 11);
    scan(&t);
    expect(t, T_SCOPE, 3, 11, 3, 13);
    scan(&t);
    expect(t, T_IDENT, 3, 13, 3, 14);
    scan(&t);
    expect(t, T_EOF, 3, 14, 3, 14);
    assert(t.span.end.offset == strlen(source));
    fclose(Infile);

    const char *bom_source = "\xef\xbb\xbfval x";
    Infile = tmpfile();
    assert(Infile);
    assert(fwrite(bom_source, 1, strlen(bom_source), Infile) == strlen(bom_source));
    rewind(Infile);
    scanner_reset();
    scan(&t);
    expect(t, T_VAL, 1, 4, 1, 7);
    assert(t.span.start.offset == 3 && t.span.end.offset == 6);
    fclose(Infile);
    return 0;
}
