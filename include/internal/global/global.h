//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

#include <setjmp.h>
#include <stdio.h>


#include "internal/scanner/token.h"

#ifndef extern_
#define extern_ extern
#endif

#define TEXTLEN 512
#define NSYMBOLS 1024

struct symtable {
  char *name;
  int type;                    // data type
  int stype;                   // structural type: S_VAR / S_FUNC
  int class;                   // C_GLOBAL / C_LOCAL / C_PARAM
  int size;                    // number of elements (1 for scalars)
  int posn;                    // stack offset, or string label id
  int endlabel;                // function epilogue label
  int nparams;                 // for functions
  int param_types[MAX_PARAMS]; // function parameter types survive local symbol
                               // cleanup
  struct ast_node *default_argument;
  int out_of_scope;
  int mutable;      // variable binding can be reassigned
  int unsafe_fn;    // calls require an unsafe context
  int method_owner; // struct symbol id + 1; zero for ordinary functions
  int method_pointer;
  int method_private;
  int generic_template;
  int type_params; // explicit type parameters of a free function
  char *method_name;
  char *trace_name;
  const char *source_path;
  source_span declaration;
};

extern_ int Line;
extern_ int Putback;
extern_ FILE *Infile;
extern_ FILE *Outfile;
extern_ token Token;
extern_ char Text[TEXTLEN + 1];

extern_ struct symtable Gsym[NSYMBOLS];
extern_ int Globs;
extern_ int GlobalSymbolLimit;
extern_ int Locls;
extern_ int Functionid;
extern_ int LocalOffset;
extern_ int UnsafeDepth;
extern_ int LoopDepth;
extern_ int SwitchDepth;
extern_ const char *SourcePath;
extern_ int CheckMode;
extern_ int TreeMode;
extern_ int WindowsTarget;
extern_ int ScannerActive;
extern_ source_pos ScannerCursor;
extern_ source_pos ScannerTokenStart;
extern_ source_pos ScannerPreviousEnd;
extern_ source_span DiagnosticSpan;
extern_ int DiagnosticSpanSet;
extern_ int DiagnosticCount;
extern_ jmp_buf *RecoveryPoint;
extern_ jmp_buf *ScannerProbe;
extern_ int ScannerBraceDepth;
