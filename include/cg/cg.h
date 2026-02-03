//
// Created by s chernyavskiy on 03.02.2026.
//

#ifndef KERN_CG_H
#define KERN_CG_H

int cgload(int value);

int cgadd(int r1, int r2);

int cgmul(int r1, int r2);

int cgsub(int r1, int r2);

int cgdiv(int r1, int r2);

void cgprintint(int r);

void cgpreamble(void);

void cgpostamble(void);

void freeall_registers(void);

int cgloadglob(char *identifier);

int cgloadint(int value);

int cgstorglob(int r, char *identifier);

void cgglobsym(char *sym);

void genglobsym(char *s);

#endif //KERN_CG_H