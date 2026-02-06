//
// Created by s chernyavskiy on 03.02.2026.
//

#include <internal/cg/cg.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <internal/ast/node.h>

#include <internal/global/global.h>
#include <internal/util/util.h>

static int freereg[4];
static char *reglist[4] = {"%r8", "%r9", "%r10", "%r11"};
static char *breglist[4] = {"%r8b", "%r9b", "%r10b", "%r11b"};

static char *cmplist[] =
        {"sete", "setne", "setl", "setg", "setle", "setge"};

const char *invjump(int op) {
    switch (op) {
        case A_EQ: return "jne";
        case A_NE: return "je";
        case A_LT: return "jge";
        case A_LE: return "jg";
        case A_GT: return "jle";
        case A_GE: return "jl";
        default: fatalf("bad compare op");
    }
}

static int alloc_register(void);

static void free_register(int reg);

int cgload(int value) {
    int r = alloc_register();

    fprintf(Outfile, "\tmovq\t$%d, %s\n", value, reglist[r]);

    return r;
}

int cgadd(int r1, int r2) {
    fprintf(Outfile, "\taddq\t%s, %s\n", reglist[r1], reglist[r2]);
    free_register(r1);
    return r2;
}

int cgmul(int r1, int r2) {
    fprintf(Outfile, "\timulq\t%s, %s\n", reglist[r1], reglist[r2]);
    free_register(r1);
    return r2;
}

int cgsub(int r1, int r2) {
    fprintf(Outfile, "\tsubq\t%s, %s\n", reglist[r2], reglist[r1]);
    free_register(r2);
    return r1;
}

int cgdiv(int r1, int r2) {
    fprintf(Outfile, "\tmovq\t%s,%%rax\n", reglist[r1]);
    fprintf(Outfile, "\tcqo\n");
    fprintf(Outfile, "\tidivq\t%s\n", reglist[r2]);
    fprintf(Outfile, "\tmovq\t%%rax,%s\n", reglist[r1]);
    free_register(r2);
    return r1;
}

void cgprintint(int r) {
    fprintf(Outfile, "\tmovq\t%s, %%rdi\n", reglist[r]);
    fprintf(Outfile, "\tcall\tprintint\n");
    free_register(r);
}

void freeall_registers(void) {
    freereg[0] = freereg[1] = freereg[2] = freereg[3] = 1;
}

static int alloc_register(void) {
    for (int i = 0; i < 4; i++) {
        if (freereg[i]) {
            freereg[i] = 0;
            return i;
        }
    }
    fatalf("out of registers!\n");
}

static void free_register(int reg) {
    if (freereg[reg] != 0) {
        fatalf("error trying to free register %d : %s\n", reg, strerror(errno));
    }
    freereg[reg] = 1;
}

void cgpreamble() {
    freeall_registers();
    fputs("\t.text\n"
          ".LC0:\n"
          "\t.string\t\"%d\\n\"\n"
          "printint:\n"
          "\tpushq\t%rbp\n"
          "\tmovq\t%rsp, %rbp\n"
          "\tsubq\t$16, %rsp\n"
          "\tmovl\t%edi, -4(%rbp)\n"
          "\tmovl\t-4(%rbp), %eax\n"
          "\tmovl\t%eax, %esi\n"
          "\tleaq	.LC0(%rip), %rdi\n"
          "\tmovl	$0, %eax\n"
          "\tcall	printf@PLT\n" "\tnop\n" "\tleave\n" "\tret\n" "\n", Outfile);
}

void cgfuncpreamble(char *name) {
    fprintf(Outfile,
            "\t.text\n"
            "\t.globl\t%s\n"
            "\t.type\t%s, @function\n"
            "%s:\n" "\tpushq\t%%rbp\n"
            "\tmovq\t%%rsp, %%rbp\n", name, name, name);
}

void cgfuncpostamble() {
    fputs("\tmovl $0, %eax\n" "\tpopq     %rbp\n" "\tret\n", Outfile);
}

void cgpostamble() {
    fputs(
        "\tmovl	$0, %eax\n"
        "\tpopq	%rbp\n"
        "\tret\n",
        Outfile);
}

int cgloadglob(char *identifier) {
    if (identifier == NULL) {
        fprintf(stderr, "ERROR: NULL identifier in cgloadglob!\n");
        identifier = "temp_i";
    }

    int r = alloc_register();

    fprintf(Outfile, "\tmovq\t%s(\%%rip), %s\n", identifier, reglist[r]);
    return r;
}

int cgstorglob(int r, char *identifier) {
    fprintf(Outfile, "\tmovq\t%s, %s(\%%rip)\n", reglist[r], identifier);
    return r;
}

int cgloadint(int value) {
    int r = alloc_register();

    fprintf(Outfile, "\tmovq\t$%d, %s\n", value, reglist[r]);
    return r;
}

void cgglobsym(char *sym) {
    fprintf(Outfile, "\t.comm\t%s,8,8\n", sym);
}

void genglobsym(char *s) {
    cgglobsym(s);
}

static int cgcompare(int r1, int r2, char *how) {
    fprintf(Outfile, "\tcmpq\t%s, %s\n", reglist[r2], reglist[r1]);
    fprintf(Outfile, "\t%s\t%s\n", how, breglist[r2]);
    fprintf(Outfile, "\tandq\t$255,%s\n", reglist[r2]);
    free_register(r1);
    return r2;
}

int cgcompare_and_set(int ast_op, int r1, int r2) {
    if (ast_op < A_EQ || ast_op > A_GE)
        fatalf("bad ast_op in cgcompare_and_set()");

    fprintf(Outfile, "\tcmpq\t%s, %s\n", reglist[r2], reglist[r1]);
    fprintf(Outfile, "\t%s\t%s\n", cmplist[ast_op - A_EQ], breglist[r2]);
    fprintf(Outfile, "\tmovzbq\t%s, %s\n", breglist[r2], reglist[r2]);
    free_register(r1);
    return r2;
}

int cgcompare_and_jump(int ast_op, int r1, int r2, int label) {
    if (ast_op < A_EQ || ast_op > A_GE)
        fatalf("bad ast_op in cgcompare_and_set()");

    fprintf(Outfile, "\tcmpq\t%s, %s\n", reglist[r2], reglist[r1]);
    fprintf(Outfile, "\t%s\tL%d\n", invjump(ast_op), label);
    freeall_registers();
    return NOREG;
}

int cgequal(int r1, int r2) { return (cgcompare(r1, r2, "sete")); }
int cgnotequal(int r1, int r2) { return (cgcompare(r1, r2, "setne")); }
int cglessthan(int r1, int r2) { return (cgcompare(r1, r2, "setl")); }
int cggreaterthan(int r1, int r2) { return (cgcompare(r1, r2, "setg")); }
int cglessequal(int r1, int r2) { return (cgcompare(r1, r2, "setle")); }
int cggreaterequal(int r1, int r2) { return (cgcompare(r1, r2, "setge")); }

void cglabel(int l) {
    fprintf(Outfile, "L%d:\n", l);
}

void cgjump(int l) {
    fprintf(Outfile, "\tjmp\tL%d\n", l);
}
