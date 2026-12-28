//
// Created by s chernyavskiy on 03.02.2026.
//

#pragma once
#include <stdint.h>

int cgload(int value);

int cgadd(int r1, int r2);

int cgmul(int r1, int r2);

int cgsub(int r1, int r2);

int cgdiv(int r1, int r2);

void cgprintint(int r);

void cgpreamble(const char *entry);

void cgfuncpostamble(int return_type);

void cgfuncpreamble(char *name, int locals, const char *trace);

void cgpostamble(void);

void freeall_registers(void);

int cgloadsymbol(int id);
int cgthunkpreamble(char *name, const char *trace);

void cgsetint(int r, int64_t x);
int cgloadint(int64_t value);
int cgmod(int r1, int r2);
int cgfloatneg(int r, int type);
int cgwidth(int r, int type);
int cgnot(int r);
int cgmove(int target, int source);
int cgdup(int source);
int cgclone(int source, int size);
void cgspill(int r);
int cgpeek(void);
int cgunspill(void);
int cgtest_and_jump_nonzero(int r, int label);

int cgstoresymbol(int r, int id);

void cgglobsym(char *sym);

void genglobsym(char *s);
int cgaddress(int id);
int cgderef(int r, int type);
int cgstorderef(int value, int address, int type);
int cgscale(int r, int size);
int cgstring(char *text, int length);
int cgstackaddr(int offset);
int cgfieldload(int address, int offset, int type);
int cgfieldstore(int value, int address, int offset, int type);
void cginitfield(int value, int offset, int type);
int cgalloc(int count_reg, int element_size);
int cgunionnew(int payload_reg, int tag);
int cguniontag(int union_reg);
int cgunionhas(int union_reg, int tag);
int cgunionget(int union_reg, int tag);
int cgnewstruct(int size, int slot);
int cgloadslot(int slot);
void cgdiscard(int r);
int cgsave(void);
void cgrestore(int saved);
void cgpusharg(int r);
void cgqueuecall(int argc, const char *runtime);
int cgcallresult(void);
void cgpoll(void);
int cgcall(char *name, int argc);
int cgloadfuncaddress(char *name);
int cgcallindirect(int argc);
int cgsyscall(int argc);
void cgreturn(int r, int label, int type);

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
int cgtest_and_jump(int r, int label);
