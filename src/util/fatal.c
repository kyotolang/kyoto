//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/util/util.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <internal/global/global.h>

void json_string(const char *value)
{
    putchar('"');
    for (const unsigned char *p = (const unsigned char *)value; *p; p++)
    {
        if (*p == '"' || *p == '\\')
        {
            putchar('\\');
            putchar(*p);
        }
        else if (*p == '\n')
            fputs("\\n", stdout);
        else if (*p == '\r')
            fputs("\\r", stdout);
        else if (*p == '\t')
            fputs("\\t", stdout);
        else if (*p < 32)
            printf("\\u%04x", *p);
        else
            putchar(*p);
    }
    putchar('"');
}

void diagnostic_at(source_span span)
{
    DiagnosticSpan = span;
    DiagnosticSpanSet = 1;
}

void fatalf(const char *msg, ...)
{
    if (ScannerProbe)
        longjmp(*ScannerProbe, 1);
    va_list args;
    va_start(args, msg);

    if (CheckMode)
    {
        char message[2048];
        vsnprintf(message, sizeof(message), msg, args);
        size_t length = strlen(message);
        while (length && (message[length - 1] == '\n' || message[length - 1] == '\r'))
            message[--length] = 0;
        source_span span = DiagnosticSpanSet ? DiagnosticSpan : ScannerActive ? (source_span){ScannerTokenStart, ScannerCursor}
                                                                              : Token.span;
        if (!SourcePath)
            span = (source_span){{0, 1, 1}, {0, 1, 1}};
        fputs("{\"path\":", stdout);
        json_string(SourcePath ? SourcePath : "");
        printf(",\"start\":{\"line\":%d,\"column\":%d,\"offset\":%zu}",
               span.start.line, span.start.column, span.start.offset);
        printf(",\"end\":{\"line\":%d,\"column\":%d,\"offset\":%zu},\"message\":",
               span.end.line, span.end.column, span.end.offset);
        json_string(message);
        fputs("}\n", stdout);
        fflush(stdout);
        DiagnosticCount++;
        DiagnosticSpanSet = 0;
    }
    else
        vfprintf(stderr, msg, args);

    va_end(args);
    if (CheckMode && RecoveryPoint && DiagnosticCount < 32)
        longjmp(*RecoveryPoint, 1);
    exit(1);
}
