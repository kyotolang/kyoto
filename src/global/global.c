//
// Created by chernyavskiy on 2/4/26.
//

#include <internal/global/global.h>

int Line = 0;
int Putback = 0;
FILE *Infile = NULL;
FILE *Outfile = NULL;
token Token;
char Text[TEXTLEN + 1] = {0};

struct symtable Gsym[NSYMBOLS];
int Globs = 0;
int GlobalSymbolLimit = NSYMBOLS - 1;
int Locls = NSYMBOLS - 1;
int Functionid = -1;
int LocalOffset = 0;
int UnsafeDepth = 0;
int LoopDepth = 0;
int SwitchDepth = 0;
const char *SourcePath = NULL;
int CheckMode = 0;
int TreeMode = 0;
int WindowsTarget = 0;
jmp_buf *ScannerProbe = NULL;
int ScannerActive = 0;
source_pos ScannerCursor = {0, 1, 1};
source_pos ScannerTokenStart = {0, 1, 1};
source_pos ScannerPreviousEnd = {0, 1, 1};
source_span DiagnosticSpan;
int DiagnosticSpanSet = 0;
int DiagnosticCount = 0;
jmp_buf *RecoveryPoint = NULL;
int ScannerBraceDepth = 0;
