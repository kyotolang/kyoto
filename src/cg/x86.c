#include <internal/cg/cg.h>
#include <stdio.h>
#include <string.h>
#include <internal/ast/node.h>
#include <internal/global/global.h>
#include <internal/sym/symbol.h>
#include <internal/util/util.h>

static int free_reg[4];
static char *reg[4] = {"%r8", "%r9", "%r10", "%r11"}, *byte[4] = {"%r8b", "%r9b", "%r10b", "%r11b"};
static char *reg32[4] = {"%r8d", "%r9d", "%r10d", "%r11d"};
static char *reg16[4] = {"%r8w", "%r9w", "%r10w", "%r11w"};
static char *arg[6] = {"%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9"};
static int strings, frame_name, listens;
static const char *frame_trace;
static char current_section[TEXTLEN + 16];
static int stack_depth;
static int alloc(void)
{
    for (int i = 0; i < 4; i++)
        if (free_reg[i])
        {
            free_reg[i] = 0;
            return i;
        }
    fatalf("out of registers\n");
}
static void release(int r)
{
    if (r != NOREG)
        free_reg[r] = 1;
}
static void normalize(int r, int type)
{
    if (type == TYPE_U8 || type == TYPE_BOOL)
        fprintf(Outfile, "\tmovzbq %s, %s\n", byte[r], reg[r]);
    else if (type == TYPE_I8)
        fprintf(Outfile, "\tmovsbq %s, %s\n", byte[r], reg[r]);
    else if (type == TYPE_I16 || type == TYPE_U16)
        fprintf(Outfile, "\t%s %s, %s\n", type == TYPE_I16 ? "movswq" : "movzwq", reg16[r], reg[r]);
    else if (type == TYPE_I32)
        fprintf(Outfile, "\tmovslq %s, %s\n", reg32[r], reg[r]);
    else if (type == TYPE_U32 || type == TYPE_F32)
        fprintf(Outfile, "\tmovl %s, %s\n", reg32[r], reg32[r]);
}
void freeall_registers(void) { memset(free_reg, 1, sizeof(free_reg)); }
int cgwidth(int r, int type)
{
    normalize(r, type);
    return r;
}
int cgload(int x) { return cgloadint(x); }
void cgsetint(int r, int64_t x)
{
    fprintf(Outfile, "\tmovabsq $%lld, %s\n", (long long)x, reg[r]);
}
int cgloadint(int64_t x)
{
    int r = alloc();
    cgsetint(r, x);
    return r;
}
int cgadd(int a, int b)
{
    fprintf(Outfile, "\taddq %s, %s\n", reg[a], reg[b]);
    release(a);
    return b;
}
int cgmul(int a, int b)
{
    fprintf(Outfile, "\timulq %s, %s\n", reg[a], reg[b]);
    release(a);
    return b;
}
int cgsub(int a, int b)
{
    fprintf(Outfile, "\tsubq %s, %s\n", reg[b], reg[a]);
    release(b);
    return a;
}
int cgdiv(int a, int b)
{
    fprintf(Outfile, "\tmovq %s, %%rax\n\tcqo\n\tidivq %s\n\tmovq %%rax, %s\n", reg[a], reg[b], reg[a]);
    release(b);
    return a;
}
int cgmod(int a, int b)
{
    fprintf(Outfile, "\tmovq %s, %%rax\n\tcqo\n\tidivq %s\n\tmovq %%rdx, %s\n", reg[a], reg[b], reg[a]);
    release(b);
    return a;
}
int cgnot(int r)
{
    fprintf(Outfile, "\ttestq %s, %s\n\tsete %s\n\tmovzbq %s, %s\n", reg[r], reg[r], byte[r], byte[r], reg[r]);
    return r;
}
int cgmove(int target, int source)
{
    fprintf(Outfile, "\tmovq %s, %s\n", reg[source], reg[target]);
    release(source);
    return target;
}
int cgdup(int source)
{
    int r = alloc();
    fprintf(Outfile, "\tmovq %s, %s\n", reg[source], reg[r]);
    return r;
}
int cgclone(int source, int size)
{
    fputs("\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n", Outfile);
    fprintf(Outfile, "\tmovq %s, %%rdi\n\tmovq $%d, %%rsi\n", reg[source], size);
    if (stack_depth & 1)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fputs("\tcall gc_clone\n", Outfile);
    if (stack_depth & 1)
        fputs("\taddq $8, %rsp\n", Outfile);
    fputs("\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n", Outfile);
    fprintf(Outfile, "\tmovq %%rax, %s\n", reg[source]);
    return source;
}
void cgspill(int r)
{
    fprintf(Outfile, "\tpushq %s\n", reg[r]);
    stack_depth++;
    release(r);
}
int cgpeek(void)
{
    int r = alloc();
    fprintf(Outfile, "\tmovq (%%rsp), %s\n", reg[r]);
    return r;
}
int cgunspill(void)
{
    int r = alloc();
    fprintf(Outfile, "\tpopq %s\n", reg[r]);
    stack_depth--;
    return r;
}
int cgtest_and_jump_nonzero(int r, int l)
{
    fprintf(Outfile, "\ttestq %s, %s\n\tjne L%d\n", reg[r], reg[r], l);
    release(r);
    return NOREG;
}
void cgprintint(int r)
{
    (void)r;
    fatalf("print is unavailable in freestanding Kyoto; use syscall\n");
}
void cgpreamble(const char *entry)
{
    freeall_registers();
    stack_depth = 0;
    if (WindowsTarget)
    {
        // Keep a nonempty COFF section even when the root range itself is empty.
        fputs("\t.section .kroots,\"dw\"\n\t.p2align 3\n\t.quad 0\n\t.globl __kyoto_global_roots_start\n__kyoto_global_roots_start:\n"
              "\t.text\n\t.globl kyoto_start\n\t.seh_proc kyoto_start\nkyoto_start:\n"
              "\tsubq $40, %rsp\n\t.seh_stackalloc 40\n\t.seh_endprologue\n"
              "\tleaq 40(%rsp), %rdi\n\tcall gc_init\n\tcall __kyoto_init_globals\n", Outfile);
        fprintf(Outfile, "\tcall %s\n", entry);
        fputs("\tmovq %rax, %rdi\n\tcall kyoto_drain\n"
              "\tmovl %eax, %ecx\n\tcallq *__imp_ExitProcess(%rip)\n\tint3\n\t.seh_endproc\n", Outfile);
        return;
    }
    fputs("\t.section .data.kyoto_roots,\"aw\"\n\t.globl __kyoto_global_roots_start\n__kyoto_global_roots_start:\n\t.text\n\t.globl _start\n_start:\n\tmovq %rsp, %rdi\n\tcall gc_init\n\tcall __kyoto_init_globals\n", Outfile);
    fprintf(Outfile, "\tcall %s\n\tmovq %%rax, %%rdi\n\tcall kyoto_drain\n"
                     "\tmovq %%rax, %%rdi\n\tmovq $60, %%rax\n\tsyscall\n", entry);
}
void cgpostamble(void)
{
    fputs(WindowsTarget ? "\t.section .kroots,\"dw\"\n" : "\t.section .data.kyoto_roots,\"aw\"\n", Outfile);
    fputs("\t.globl __kyoto_global_roots_end\n__kyoto_global_roots_end:\n", Outfile);
    if (!WindowsTarget)
        fputs("\t.section .note.GNU-stack,\"\",@progbits\n", Outfile);
}
static void function_preamble(char *name, int locals, const char *trace, int thunk)
{
    stack_depth = 0;
    freeall_registers();
    // Keep the runtime's kyoto_frame below the parameters and local storage.
    int record = -(locals + 24);
    int frame = (-record + 15) & ~15;
    if (snprintf(current_section, sizeof(current_section), ".text.%s", name) >= (int)sizeof(current_section))
        fatalf("function name too long\n");
    if (WindowsTarget)
        fprintf(Outfile, "\t.section %s,\"xr\",discard,%s\n", current_section, name);
    else
        fprintf(Outfile, "\t.section %s,\"ax\",@progbits\n\t.type %s, @function\n", current_section, name);
    // A spawned listener subscribes before its first scheduling slice.
    frame_name = next_label();
    listens = 0;
    fprintf(Outfile, "\t.byte .Llistens%d\n", frame_name);
    fprintf(Outfile, "\t.globl %s\n%s:\n\tpushq %%rbp\n\tmovq %%rsp, %%rbp\n", name, name);
    if (frame)
        fprintf(Outfile, "\tsubq $%d, %%rsp\n", frame);
    if (!strcmp(name, "main"))
        fprintf(Outfile, "\tmovl $.Llistens%d, %%edi\n\tcall kyoto_subscribe_main\n", frame_name);
    if (thunk)
        fputs("\tmovq %rdi, -8(%rbp)\n", Outfile);
    else
        for (int i = 0; i < NSYMBOLS; i++)
            if (Gsym[i].class == C_PARAM)
            {
                int index = -Gsym[i].posn / 8 - 1;
                if (index < 6)
                    fprintf(Outfile, "\tmovq %s, %d(%%rbp)\n", arg[index], Gsym[i].posn);
                else
                    fprintf(Outfile, "\tmovq %d(%%rbp), %%rax\n\tmovq %%rax, %d(%%rbp)\n",
                            16 + 8 * (index - 6), Gsym[i].posn);
            }
    frame_trace = trace;
    fprintf(Outfile, "\tleaq %d(%%rbp), %%rdi\n\tleaq .Lframe%d(%%rip), %%rsi\n\tcall kyoto_enter\n",
            record, frame_name);
}
void cgfuncpreamble(char *name, int locals, const char *trace)
{
    function_preamble(name, locals, trace, 0);
}

int cgthunkpreamble(char *name, const char *trace)
{
    // Synthetic stringable thunks have no C_PARAM symbol to save the receiver.
    function_preamble(name, 8, trace, 1);
    return cgloadslot(-8);
}

void cgfuncpostamble(int return_type)
{
    if (stack_depth)
        fatalf("unbalanced call stack in code generator\n");
    fputs("\tpushq %rax\n\tsubq $8, %rsp\n\tcall kyoto_leave\n\taddq $8, %rsp\n\tpopq %rax\n", Outfile);
    if (return_type == TYPE_VOID)
        fputs("\txorl %eax, %eax\n", Outfile);
    fputs("\tleave\n\tret\n", Outfile);
    fprintf(Outfile, "\t.set .Llistens%d, %d\n", frame_name, listens);
    fprintf(Outfile, ".Lframe%d:\n", frame_name);
    for (const unsigned char *p = (const unsigned char *)frame_trace; *p; p++)
        fprintf(Outfile, "\t.byte %u\n", *p);
    fputs("\t.byte 0\n", Outfile);
}
int cgloadsymbol(int id)
{
    int r = alloc();
    struct symtable *s = &Gsym[id];
    if (s->class == C_GLOBAL)
        fprintf(Outfile, "\tmovq %s(%%rip), %s\n", s->name, reg[r]);
    else if (type_size(s->type) == 1)
        fprintf(Outfile, "\tmovzbq %d(%%rbp), %s\n", s->posn, reg[r]);
    else
        fprintf(Outfile, "\tmovq %d(%%rbp), %s\n", s->posn, reg[r]);
    normalize(r, s->type);
    return r;
}
int cgstoresymbol(int r, int id)
{
    struct symtable *s = &Gsym[id];
    normalize(r, s->type);
    if (s->class == C_GLOBAL)
        fprintf(Outfile, "\tmovq %s, %s(%%rip)\n", reg[r], s->name);
    else if (type_size(s->type) == 1)
        fprintf(Outfile, "\tmovb %s, %d(%%rbp)\n", byte[r], s->posn);
    else
        fprintf(Outfile, "\tmovq %s, %d(%%rbp)\n", reg[r], s->posn);
    return r;
}
void cgglobsym(char *s) { fprintf(Outfile, "\t.comm %s,8,%d\n", s, WindowsTarget ? 3 : 8); }
void genglobsym(char *s)
{
    cgglobsym(s);
    fputs(WindowsTarget ? "\t.section .kroots,\"dw\"\n" : "\t.section .data.kyoto_roots,\"aw\"\n", Outfile);
    fprintf(Outfile, "\t.quad %s\n", s);
}
int cgaddress(int id)
{
    int r = alloc();
    struct symtable *s = &Gsym[id];
    if (s->class == C_GLOBAL)
        fprintf(Outfile, "\tleaq %s(%%rip), %s\n", s->name, reg[r]);
    else
        fprintf(Outfile, "\tleaq %d(%%rbp), %s\n", s->posn, reg[r]);
    return r;
}
int cgderef(int r, int type)
{
    if (type == TYPE_I8)
        fprintf(Outfile, "\tmovsbq (%s), %s\n", reg[r], reg[r]);
    else if (type_size(type) == 1)
        fprintf(Outfile, "\tmovzbq (%s), %s\n", reg[r], reg[r]);
    else if (type_size(type) == 2)
        fprintf(Outfile, "\t%s (%s), %s\n", type == TYPE_I16 ? "movswq" : "movzwq", reg[r], reg[r]);
    else if (type == TYPE_I32)
        fprintf(Outfile, "\tmovslq (%s), %s\n", reg[r], reg[r]);
    else if (type_size(type) == 4)
        fprintf(Outfile, "\tmovl (%s), %s\n", reg[r], reg32[r]);
    else
        fprintf(Outfile, "\tmovq (%s), %s\n", reg[r], reg[r]);
    return r;
}
int cgstorderef(int value, int address, int type)
{
    normalize(value, type);
    if (type >= TYPE_STRUCT_BASE && type < TYPE_STRUCT_POINTER_BASE)
        fprintf(Outfile, "\tmovq %s, %%rdi\n\tmovq %s, %%rsi\n\tmovq $%d, %%rcx\n\trep movsb\n", reg[address], reg[value], struct_size(type - TYPE_STRUCT_BASE));
    else if (type_size(type) == 1)
        fprintf(Outfile, "\tmovb %s, (%s)\n", byte[value], reg[address]);
    else if (type_size(type) == 2)
        fprintf(Outfile, "\tmovw %s, (%s)\n", reg16[value], reg[address]);
    else if (type_size(type) == 4)
        fprintf(Outfile, "\tmovl %s, (%s)\n", reg32[value], reg[address]);
    else
        fprintf(Outfile, "\tmovq %s, (%s)\n", reg[value], reg[address]);
    release(address);
    return value;
}
int cgfloatneg(int r, int type)
{
    fprintf(Outfile, "\tbtc%s $%d, %s\n", type == TYPE_F32 ? "l" : "q",
            type == TYPE_F32 ? 31 : 63, type == TYPE_F32 ? reg32[r] : reg[r]);
    return r;
}
int cgscale(int r, int size)
{
    if (size > 1)
        fprintf(Outfile, "\timulq $%d, %s\n", size, reg[r]);
    return r;
}
int cgstring(char *text, int length)
{
    int r = alloc(), id = strings++;
    if (WindowsTarget)
        fputs("\t.pushsection .rdata,\"dr\"\n\t.p2align 3\n", Outfile);
    else
        fprintf(Outfile, "\t.section .rodata.str%d,\"a\",@progbits\n", id);
    fprintf(Outfile, ".Lstr%d:\n\t.quad .Lstr%d_data\n\t.quad %d\n.Lstr%d_data:\n", id, id, length, id);
    for (int i = 0; i < length; i++)
        fprintf(Outfile, "\t.byte %u\n", (unsigned char)text[i]);
    fputs("\t.byte 0\n", Outfile);
    if (WindowsTarget)
        fputs("\t.popsection\n", Outfile);
    else
        fprintf(Outfile, "\t.section %s,\"ax\",@progbits\n", current_section);
    fprintf(Outfile, "\tleaq .Lstr%d(%%rip), %s\n", id, reg[r]);
    return r;
}
int cgstackaddr(int offset)
{
    int r = alloc();
    fprintf(Outfile, "\tleaq %d(%%rbp), %s\n", offset, reg[r]);
    return r;
}
int cgfieldload(int address, int offset, int type)
{
    if (type_size(type) == 1)
        fprintf(Outfile, "\tmovzbq %d(%s), %s\n", offset, reg[address], reg[address]);
    else
        fprintf(Outfile, "\tmovq %d(%s), %s\n", offset, reg[address], reg[address]);
    normalize(address, type);
    return address;
}
int cgfieldstore(int value, int address, int offset, int type)
{
    normalize(value, type);
    if (type_size(type) == 1)
        fprintf(Outfile, "\tmovb %s, %d(%s)\n", byte[value], offset, reg[address]);
    else
        fprintf(Outfile, "\tmovq %s, %d(%s)\n", reg[value], offset, reg[address]);
    release(address);
    return value;
}
void cginitfield(int value, int offset, int type)
{
    if (type_size(type) == 1)
        fprintf(Outfile, "\tmovb %s, %d(%%rbp)\n", byte[value], offset);
    else
        fprintf(Outfile, "\tmovq %s, %d(%%rbp)\n", reg[value], offset);
    release(value);
}
int cgalloc(int count_reg, int element_size)
{
    fputs("\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n", Outfile);
    fprintf(Outfile, "\tmovq %s, %%rdi\n", reg[count_reg]);
    if (element_size != 1)
        fprintf(Outfile, "\tmovq $%d, %%rsi\n", element_size);
    if (stack_depth & 1)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fputs(element_size == 1 ? "\tcall gc_alloc\n" : "\tcall gc_alloc_items\n", Outfile);
    if (stack_depth & 1)
        fputs("\taddq $8, %rsp\n", Outfile);
    fputs("\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n", Outfile);
    fprintf(Outfile, "\tmovq %%rax, %s\n", reg[count_reg]);
    return count_reg;
}
int cgunionnew(int payload_reg, int tag)
{
    fputs("\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n", Outfile);
    fprintf(Outfile, "\tmovq $%d, %%rdi\n\tmovq %s, %%rsi\n", tag, reg[payload_reg]);
    if (stack_depth & 1)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fputs("\tcall gc_union_new\n", Outfile);
    if (stack_depth & 1)
        fputs("\taddq $8, %rsp\n", Outfile);
    fputs("\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n", Outfile);
    fprintf(Outfile, "\tmovq %%rax, %s\n", reg[payload_reg]);
    return payload_reg;
}
int cguniontag(int union_reg)
{
    fprintf(Outfile, "\tmovq (%s), %s\n", reg[union_reg], reg[union_reg]);
    return union_reg;
}
int cgunionhas(int union_reg, int tag)
{
    fprintf(Outfile, "\tcmpq $%d, (%s)\n\tsete %s\n\tmovzbq %s, %s\n",
            tag, reg[union_reg], byte[union_reg], byte[union_reg], reg[union_reg]);
    return union_reg;
}
int cgunionget(int union_reg, int tag)
{
    fputs("\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n", Outfile);
    fprintf(Outfile, "\tmovq %s, %%rdi\n\tmovq $%d, %%rsi\n", reg[union_reg], tag);
    if (stack_depth & 1)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fputs("\tcall gc_union_get\n", Outfile);
    if (stack_depth & 1)
        fputs("\taddq $8, %rsp\n", Outfile);
    fputs("\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n", Outfile);
    fprintf(Outfile, "\tmovq %%rax, %s\n", reg[union_reg]);
    return union_reg;
}
int cgnewstruct(int size, int slot)
{
    int r = cgloadint(size);
    cgalloc(r, 1);
    fprintf(Outfile, "\tmovq %s, %d(%%rbp)\n", reg[r], slot);
    release(r);
    return NOREG;
}
int cgloadslot(int slot)
{
    int r = alloc();
    fprintf(Outfile, "\tmovq %d(%%rbp), %s\n", slot, reg[r]);
    return r;
}
void cgdiscard(int r) { release(r); }
int cgsave(void)
{
    int saved = 0;
    for (int i = 0; i < 4; i++)
        if (!free_reg[i])
        {
            fprintf(Outfile, "\tpushq %s\n", reg[i]);
            saved |= 1 << i;
            stack_depth++;
        }
    return saved;
}
void cgrestore(int saved)
{
    for (int i = 3; i >= 0; i--)
        if (saved & (1 << i))
        {
            fprintf(Outfile, "\tpopq %s\n", reg[i]);
            stack_depth--;
        }
}
void cgpusharg(int r)
{
    fprintf(Outfile, "\tpushq %s\n", reg[r]);
    stack_depth++;
    release(r);
}
void cgqueuecall(int argc, const char *runtime)
{
    fputs("\tmovq %rsp, %rdi\n", Outfile);
    fprintf(Outfile, "\tmovl $%d, %%esi\n", argc);
    int padding = (stack_depth & 1) ? 8 : 0;
    if (padding)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fprintf(Outfile, "\tcall %s\n", runtime);
    fprintf(Outfile, "\taddq $%d, %%rsp\n", 8 * (argc + 1) + padding);
    stack_depth -= argc + 1;
}
void cgpoll(void)
{
    int done = next_label();
    fprintf(Outfile, "\tcmpl $0, __kyoto_poll_flags(%%rip)\n\tje L%d\n", done);
    int saved = cgsave();
    if (stack_depth & 1)
        fputs("\tsubq $8, %rsp\n", Outfile);
    fputs("\tcall kyoto_poll\n", Outfile);
    if (stack_depth & 1)
        fputs("\taddq $8, %rsp\n", Outfile);
    cgrestore(saved);
    cglabel(done);
}
static int compare(int op, int a, int b)
{
    static char *cc[] = {"sete", "setne", "setl", "setle", "setg", "setge"};
    fprintf(Outfile, "\tcmpq %s, %s\n\t%s %s\n\tmovzbq %s, %s\n", reg[b], reg[a], cc[op - A_EQ], byte[b], byte[b], reg[b]);
    release(a);
    return b;
}
int cgcompare_and_set(int op, int a, int b) { return compare(op, a, b); }
int cgcompare_and_jump(int op, int a, int b, int l)
{
    static char *j[] = {"jne", "je", "jge", "jg", "jle", "jl"};
    fprintf(Outfile, "\tcmpq %s, %s\n\t%s L%d\n", reg[b], reg[a], j[op - A_EQ], l);
    freeall_registers();
    return NOREG;
}
int cgtest_and_jump(int r, int l)
{
    fprintf(Outfile, "\ttestq %s, %s\n\tje L%d\n", reg[r], reg[r], l);
    release(r);
    return NOREG;
}
int cgequal(int a, int b) { return compare(A_EQ, a, b); }
int cgnotequal(int a, int b) { return compare(A_NE, a, b); }
int cglessthan(int a, int b) { return compare(A_LT, a, b); }
int cggreaterthan(int a, int b) { return compare(A_GT, a, b); }
int cglessequal(int a, int b) { return compare(A_LE, a, b); }
int cggreaterequal(int a, int b) { return compare(A_GE, a, b); }
void cglabel(int l) { fprintf(Outfile, "L%d:\n", l); }
void cgjump(int l) { fprintf(Outfile, "\tjmp L%d\n", l); }
int cgcall(char *name, int argc)
{
    if (name && !strcmp(name, "kyoto_wait_panic"))
        listens = 1;
    int indirect = !name;
    int consumed = argc + indirect;
    int extra = argc > 6 ? argc - 6 : 0;
    int cleanup;
    if (extra)
    {
        // Evaluation pushes left to right. Duplicate only overflow arguments
        // in reverse order, keeping argument seven at the top of the stack.
        fputs("\tmovq %rsp, %r11\n", Outfile);
        for (int i = 0; i < 6; i++)
            fprintf(Outfile, "\tmovq %d(%%r11), %s\n", 8 * (argc - i - 1), arg[i]);
        if (indirect)
            fprintf(Outfile, "\tmovq %d(%%r11), %%rax\n", 8 * argc);
        int pad = (stack_depth + extra) & 1;
        if (pad)
            fputs("\tsubq $8, %rsp\n", Outfile);
        for (int i = 0; i < extra; i++)
            fprintf(Outfile, "\tpushq %d(%%r11)\n", 8 * i);
        cleanup = consumed + extra + pad;
    }
    else
    {
        for (int i = argc - 1; i >= 0; i--)
            fprintf(Outfile, "\tpopq %s\n", arg[i]);
        if (indirect)
            fputs("\tpopq %rax\n", Outfile);
        cleanup = (stack_depth - consumed) & 1;
        if (cleanup)
            fputs("\tsubq $8, %rsp\n", Outfile);
    }
    stack_depth -= consumed;
    fprintf(Outfile, "\tcall %s\n", indirect ? "*%rax" : name);
    if (cleanup)
        fprintf(Outfile, "\taddq $%d, %%rsp\n", cleanup * 8);
    return cgcallresult();
}
int cgloadfuncaddress(char *name)
{
    int r = alloc();
    fprintf(Outfile, "\tleaq %s(%%rip), %s\n", name, reg[r]);
    return r;
}
int cgcallindirect(int argc)
{
    return cgcall(NULL, argc);
}
int cgsyscall(int argc)
{
    if (argc < 1 || argc > 7)
        fatalf("syscall expects 1..7 arguments\n");
    cgqueuecall(argc - 1, "kyoto_syscall");
    return cgcallresult();
}
int cgcallresult(void)
{
    int out = alloc();
    fprintf(Outfile, "\tmovq %%rax, %s\n", reg[out]);
    return out;
}
void cgreturn(int r, int l, int type)
{
    if (r != NOREG)
    {
        normalize(r, type);
        fprintf(Outfile, "\tmovq %s, %%rax\n", reg[r]);
        release(r);
    }
    cgjump(l);
}
