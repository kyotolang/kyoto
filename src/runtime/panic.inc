static void panic_write(const char *text)
{
    int64_t size = 0;
    while (text[size])
        size++;
    kyoto_io_write(2, text, size);
}

static void report_unread(void)
{
    for (struct panic_event *event = events; event; event = event->next)
    {
        panic_write("unhandled panic: ");
        kyoto_io_write(2, event->message->data, event->message->size);
        panic_write("\n");
        kyoto_io_write(2, event->trace.data, event->trace.size);
        panic_write("\n");
    }
}

static __attribute__((noreturn)) void finish_task(struct coroutine *task)
{
    if (task == &main_coroutine)
        kyoto_io_exit(kyoto_drain(0));
    switch_to_scheduler(current_worker());
    __builtin_unreachable();
}

KYOTO_ABI void *kyoto_wait_panic(void)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct worker *worker = current_worker();
    struct coroutine *task = worker->task;
    lock_runtime();
    if (!task->subscribed)
    {
        task->subscribed = 1;
        subscriptions++;
    }
    if (events)
    {
        task->event = events;
        events = events->next;
        task->event->next = NULL;
        if (!events)
            events_tail = &events;
        unlock_runtime();
    }
    else
    {
        *listeners_tail = task;
        listeners_tail = &task->next_waiting;
        parked_listeners++;
        if (draining && running_tasks == parked_listeners)
            notify(&drained);
        suspend_locked(worker, task, roots);
    }
    if (task->closing)
    {
        task->recovery = NULL;
        while (task->frame)
            kyoto_leave();
        finish_task(task);
    }
    struct panic_event *event = task->event;
    task->event = NULL;
    return event;
}

static struct panic_event *capture_panic(struct coroutine *task, const struct kyoto_string *message)
{
    static const char prefix[] = "  in ";
    size_t length = 0;
    for (struct kyoto_frame *frame = task->frame; frame; frame = frame->previous)
    {
        length += sizeof(prefix) - 1 + (frame->previous != NULL);
        for (const char *p = frame->name; *p; p++)
            length++;
    }

    struct panic_event *event = gc_alloc(sizeof(*event) + length);
    event->message = message;
    event->stack_trace = &event->trace;
    event->coroutine_id = task->id;
    event->next = NULL;
    event->trace.data = event->bytes;
    event->trace.size = length;
    char *out = event->bytes;
    for (struct kyoto_frame *frame = task->frame; frame; frame = frame->previous)
    {
        for (const char *p = prefix; *p; p++)
            *out++ = *p;
        for (const char *p = frame->name; *p; p++)
            *out++ = *p;
        if (frame->previous)
            *out++ = '\n';
    }
    return event;
}

static void publish_panic(struct panic_event *event)
{
    lock_runtime();
    if (listeners)
    {
        struct coroutine *listener = listeners;
        listeners = listener->next_waiting;
        if (!listeners)
            listeners_tail = &listeners;
        parked_listeners--;
        listener->event = event;
        wake_waiter(listener);
    }
    else
    {
        *events_tail = event;
        events_tail = &event->next;
    }
    unlock_runtime();
}

struct panic_boundary
{
    uintptr_t registers[9];
    struct panic_boundary *previous;
    struct kyoto_frame *frame;
    const struct kyoto_string *volatile message;
};

// The boundary and handler are on the same Kyoto stack, even if a worker
// moved the coroutine. Save the SysV nonvolatile state and the return PC.
static KYOTO_ABI __attribute__((naked, noinline, returns_twice)) int save_panic_boundary(uintptr_t *registers)
{
    __asm__ volatile(
        "movq %rbx, 0(%rdi)\n\tmovq %rbp, 8(%rdi)\n\t"
        "movq %r12, 16(%rdi)\n\tmovq %r13, 24(%rdi)\n\t"
        "movq %r14, 32(%rdi)\n\tmovq %r15, 40(%rdi)\n\t"
        "leaq 8(%rsp), %rax\n\tmovq %rax, 48(%rdi)\n\t"
        "movq (%rsp), %rax\n\tmovq %rax, 56(%rdi)\n\t"
        "stmxcsr 64(%rdi)\n\tfnstcw 68(%rdi)\n\txorl %eax, %eax\n\tretq");
}

static KYOTO_ABI __attribute__((naked, noinline, noreturn)) void resume_panic_boundary(uintptr_t *registers)
{
    __asm__ volatile(
        "movq 0(%rdi), %rbx\n\tmovq 8(%rdi), %rbp\n\t"
        "movq 16(%rdi), %r12\n\tmovq 24(%rdi), %r13\n\t"
        "movq 32(%rdi), %r14\n\tmovq 40(%rdi), %r15\n\t"
        "ldmxcsr 64(%rdi)\n\tfldcw 68(%rdi)\n\t"
        "movq 48(%rdi), %rsp\n\tmovl $1, %eax\n\tjmp *56(%rdi)");
}

static KYOTO_ABI const struct kyoto_string *call_protected(cleanup_fn handler, const uintptr_t *values, size_t count)
{
    struct coroutine *task = current();
    struct panic_boundary boundary;
    boundary.previous = task->recovery;
    boundary.frame = task->frame;
    boundary.message = NULL;
    task->recovery = &boundary;
    if (!save_panic_boundary(boundary.registers))
        invoke(handler, values, count);
    task->recovery = boundary.previous;
    return boundary.message;
}

KYOTO_ABI void *kyoto_recover(const uintptr_t *arguments, size_t count)
{
    uintptr_t values[MAX_PARAMS];
    for (size_t i = 0; i < MAX_PARAMS; i++)
        values[i] = i < count ? arguments[count - 1 - i] : 0;
    const struct kyoto_string *message = call_protected((cleanup_fn)arguments[count], values, count);
    return gc_union_new(message != NULL, (uintptr_t)message);
}

KYOTO_ABI __attribute__((noreturn)) void kyoto_panic(const struct kyoto_string *message)
{
    struct coroutine *task = current();
    struct panic_boundary *boundary = task->recovery;
    if (boundary)
    {
        boundary->message = message;
        while (task->frame != boundary->frame)
            kyoto_leave();
        resume_panic_boundary(boundary->registers);
    }
    lock_runtime();
    int monitored = subscriptions > (size_t)task->subscribed;
    unlock_runtime();
    if (monitored)
    {
        // Deferred calls can park or trigger GC. Keep a root on this stack.
        struct panic_event *volatile event = capture_panic(task, message);
        while (task->frame)
            kyoto_leave();
        publish_panic(event);
        finish_task(task);
    }
    panic_write("panic: ");
    kyoto_io_write(2, message->data, message->size);
    panic_write("\n");
    for (struct kyoto_frame *frame = task->frame; frame; frame = frame->previous)
    {
        panic_write("  in ");
        panic_write(frame->name);
        panic_write("\n");
    }
    while (task->frame)
        kyoto_leave();
    kyoto_io_exit(1);
}
