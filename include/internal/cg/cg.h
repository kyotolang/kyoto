//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once

int cgload(int value);

int cgadd(int r1, int r2);

int cgmul(int r1, int r2);

int cgsub(int r1, int r2);

int cgdiv(int r1, int r2);

void cgprintint(int r);

void cgpreamble(void);

void cgfuncpostamble();

void cgfuncpreamble(char *name);

void cgpostamble(void);

void freeall_registers(void);

int cgloadglob(char *identifier);

int cgloadint(int value);

int cgstorglob(int r, char *identifier);

void cgglobsym(char *sym);

void genglobsym(char *s);

int cgequal(int r1, int r2);

int cgnotequal(int r1, int r2);

int cglessthan(int r1, int r2);

int cggreaterthan(int r1, int r2);

int cglessequal(int r1, int r2);

int cggreaterequal(int r1, int r2);

void cglabel(int l);

void cgjump(int l);

int cgcompare_and_set(int ast_op, int r1, int r2);

int cgcompare_and_jump(int ast_op, int r1, int r2, int label);
