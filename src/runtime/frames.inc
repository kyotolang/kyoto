static KYOTO_ABI __attribute__((naked, noinline)) void invoke(cleanup_fn call, const uintptr_t *args, size_t count)
{
    __asm__ volatile(
        "pushq %rbp\n\tmovq %rsp, %rbp\n\tmovq %rdi, %rax\n\tmovq %rsi, %r11\n\t"
        "cmpq $6, %rdx\n\tjbe 2f\n\ttestb $1, %dl\n\tjz 1f\n\tsubq $8, %rsp\n\t"
        "1: decq %rdx\n\tpushq (%r11,%rdx,8)\n\tcmpq $6, %rdx\n\tja 1b\n\t"
        "2: movq (%r11), %rdi\n\tmovq 8(%r11), %rsi\n\tmovq 16(%r11), %rdx\n\t"
        "movq 24(%r11), %rcx\n\tmovq 32(%r11), %r8\n\tmovq 40(%r11), %r9\n\t"
        "call *%rax\n\tleave\n\tret");
}

struct cleanup
{
    struct cleanup *next;
    cleanup_fn call;
    size_t count;
    uintptr_t args[];
};

// The compiler links one of these records into the stack for each call
struct kyoto_frame
{
    struct kyoto_frame *previous;
    struct cleanup *cleanups;
    const char *name;
};

KYOTO_ABI void kyoto_enter(struct kyoto_frame *frame, const char *name)
{
    struct coroutine *task = current();
    frame->previous = task->frame;
    frame->cleanups = NULL;
    frame->name = name;
    task->frame = frame;
    if (__atomic_load_n(&__kyoto_poll_flags, __ATOMIC_ACQUIRE))
        kyoto_poll();
}

KYOTO_ABI void kyoto_defer(const uintptr_t *arguments, size_t count)
{
    struct cleanup *entry = gc_alloc(sizeof(*entry) + (count < 6 ? 6 : count) * sizeof(uintptr_t));
    entry->count = count;
    entry->call = (cleanup_fn)arguments[count];
    for (size_t i = 0; i < count; i++)
        entry->args[i] = arguments[count - 1 - i];
    struct kyoto_frame *frame = current()->frame;
    entry->next = frame->cleanups;
    frame->cleanups = entry;
}

KYOTO_ABI void kyoto_leave(void)
{
    struct coroutine *task = current();
    struct kyoto_frame *frame = task->frame;
    while (frame->cleanups)
    {
        struct cleanup *entry = frame->cleanups;
        frame->cleanups = entry->next;
        invoke(entry->call, entry->args, entry->count);
    }
    task->frame = frame->previous;
}

