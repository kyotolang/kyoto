static void switch_to_scheduler(struct worker *worker);

KYOTO_ABI void kyoto_poll(void)
{
    struct worker *worker = current_worker();
    struct coroutine *task = worker->task;
    int flags = __atomic_load_n(&__kyoto_poll_flags, __ATOMIC_ACQUIRE);
    if (!(flags & GC_REQUESTED) &&
        (!(flags & WORK_READY) || task == &main_coroutine || --task->budget))
        return;

    uintptr_t roots[5];
    save_thread_roots(roots);
    lock_runtime();
    task->stack_bottom = (uintptr_t)roots;
    resume_thread_locked(task);
    if (task != &main_coroutine && !task->budget && ready)
    {
        task->suspended_at = (uintptr_t)roots;
        unlock_runtime();
        switch_to_scheduler(worker);
        return;
    }
    if (!task->budget)
        task->budget = SLICE_CHECKS;
    unlock_runtime();
}

enum { COROUTINE_STACK = 1024 * 1024, STACK_GUARD = 4096 };
#ifdef _WIN32
enum { FLOAT_SWITCH = 1 };
#endif

#ifndef _WIN32
static long futex(int *address, long operation, int value)
{
    register long result __asm__("rax") = 202;
    register long timeout __asm__("r10") = 0;
    __asm__ volatile("syscall" : "+a"(result)
                     : "D"(address), "S"(operation), "d"((long)value), "r"(timeout)
                     : "rcx", "r11", "memory");
    return result;
}
#endif

static void init_signal(struct signal *signal)
{
#ifdef _WIN32
    signal->event = CreateEventW(NULL, 0, 0, NULL);
    if (!signal->event)
        out_of_memory();
#else
    signal->generation = 0;
#endif
}

// this should make both the predicate and notification use the runtime lock
static void notify(struct signal *signal)
{
#ifdef _WIN32
    SetEvent(signal->event);
#else
    __atomic_add_fetch(&signal->generation, 1, __ATOMIC_RELAXED);
    futex(&signal->generation, 129, 1); // FUTEX_WAKE_PRIVATE
#endif
}

static void wait_signal(struct signal *signal)
{
#ifndef _WIN32
    int expected = __atomic_load_n(&signal->generation, __ATOMIC_RELAXED);
#endif
    unlock_runtime();
#ifdef _WIN32
    WaitForSingleObject(signal->event, UINT32_MAX);
#else
    futex(&signal->generation, 128, expected); // FUTEX_WAIT_PRIVATE
#endif
    lock_runtime();
}

static unsigned int processor_count(void)
{
#ifdef _WIN32
    unsigned int count = GetActiveProcessorCount(0xffff);
#else
    unsigned char mask[1024];
    register long size __asm__("rax") = 204; // sched_getaffinity
    __asm__ volatile("syscall" : "+a"(size) : "D"(0L), "S"(sizeof(mask)), "d"(mask)
                     : "rcx", "r11", "memory");
    unsigned int count = 0;
    for (long i = 0; i < size; i++)
        for (unsigned int bits = mask[i]; bits; bits &= bits - 1)
            count++;
#endif
    return count ? count : 1;
}

#ifndef _WIN32
static void *allocate_stack(void)
{
    void *mapping = map_pages(COROUTINE_STACK + STACK_GUARD);
    if (!mapping)
        out_of_memory();
    register long protect __asm__("rax") = 10; // mprotect
    __asm__ volatile("syscall" : "+a"(protect)
                     : "D"(mapping), "S"((long)STACK_GUARD), "d"(0L)
                     : "rcx", "r11", "memory");
    if (protect != 0)
        out_of_memory();
    return mapping;
}

static __attribute__((naked, noinline)) void switch_stack(void **previous, void *next)
{
    __asm__ volatile(
        "pushq %rbp\n\tpushq %rbx\n\tpushq %r12\n\tpushq %r13\n\tpushq %r14\n\tpushq %r15\n\t"
        "subq $8, %rsp\n\tstmxcsr (%rsp)\n\tfnstcw 4(%rsp)\n\t"
        "movq %rsp, (%rdi)\n\tmovq %rsi, %rsp\n\t"
        "ldmxcsr (%rsp)\n\tfldcw 4(%rsp)\n\taddq $8, %rsp\n\t"
        "popq %r15\n\tpopq %r14\n\tpopq %r13\n\tpopq %r12\n\tpopq %rbx\n\tpopq %rbp\n\tretq"
    );
}
#endif

static void switch_to_scheduler(struct worker *worker)
{
#ifdef _WIN32
    SwitchToFiber(worker->fiber);
#else
    switch_stack(&worker->task->fiber, worker->fiber);
#endif
}

#ifdef _WIN32
__attribute__((noreturn)) static void coroutine_entry(void *context)
#else
__attribute__((noreturn)) static void coroutine_entry(void)
#endif
{
    struct coroutine *task = current();
#ifdef _WIN32
    (void)context;
    uintptr_t low;
    GetCurrentThreadStackLimits(&low, &task->stack_top);
#endif
    if (task->recover_panic)
        call_protected(task->call, task->args, task->count);
    else
        invoke(task->call, task->args, task->count);
    switch_to_scheduler(current_worker());
    __builtin_unreachable();
}

static void run_coroutine(struct worker *worker, struct coroutine *task)
{
    if (!task->fiber)
    {
#ifdef _WIN32
        task->fiber = CreateFiberEx(16 * 1024, COROUTINE_STACK, FLOAT_SWITCH, coroutine_entry, NULL);
        if (!task->fiber)
            out_of_memory();
#else
        task->mapping = allocate_stack();
        task->stack_top = (uintptr_t)task->mapping + COROUTINE_STACK + STACK_GUARD;
        // Floating point control state, six saved registers, entry PC and call alignment
        uintptr_t *stack = (uintptr_t *)task->stack_top - 9;
        // This just works and I dont really want to touch it anymore.
        stack[0] = UINT64_C(0x0000037f00001f80);
        stack[7] = (uintptr_t)coroutine_entry;
        task->fiber = stack;
#endif
    }
#ifdef _WIN32
    SwitchToFiber(task->fiber);
#else
    switch_stack(&worker->fiber, task->fiber);
#endif
}

static void enqueue(struct coroutine *task)
{
    task->next_ready = NULL;
    *ready_tail = task;
    ready_tail = &task->next_ready;
    __atomic_fetch_or(&__kyoto_poll_flags, WORK_READY, __ATOMIC_RELEASE);
}

static struct coroutine *dequeue(void)
{
    struct coroutine *task = ready;
    ready = task->next_ready;
    if (!ready)
    {
        ready_tail = &ready;
        __atomic_fetch_and(&__kyoto_poll_flags, ~WORK_READY, __ATOMIC_RELEASE);
    }
    return task;
}

static void retire_coroutine(struct coroutine *task)
{
    *task->live_link = task->next;
    if (task->next)
        task->next->live_link = task->live_link;
    subscriptions -= task->subscribed;
    running_tasks--;
    if (draining && running_tasks == parked_listeners)
        notify(&drained);
    unlock_runtime();
#ifdef _WIN32
    DeleteFiber(task->fiber);
#else
    unmap_pages(task->mapping, COROUTINE_STACK + STACK_GUARD);
#endif
    lock_runtime();
    task->next = free_tasks;
    free_tasks = task;
}

static void wake_worker(void)
{
    struct worker *worker = idle;
    idle = worker->next_idle;
    worker->waiting = 0;
    notify(&worker->wake);
}

#ifdef _WIN32
static unsigned long worker_entry(void *context)
#else
__attribute__((used, noinline)) static void worker_entry(struct worker *worker)
#endif
{
#ifdef _WIN32
    struct worker *worker = context;
    worker->fiber = ConvertThreadToFiberEx(NULL, FLOAT_SWITCH);
    if (!worker->fiber)
        out_of_memory();
#endif
    set_current_worker(worker);
    lock_runtime();
    while (!stopping)
    {
        if (!ready || active_workers > worker_limit)
        {
            active_workers--;
            worker->waiting = 1;
            worker->next_idle = idle;
            idle = worker;
            while (worker->waiting)
                wait_signal(&worker->wake);
            continue;
        }
        if (__atomic_load_n(&__kyoto_poll_flags, __ATOMIC_RELAXED) & GC_REQUESTED)
        {
            unlock_runtime();
            yield_thread();
            lock_runtime();
            continue;
        }

        struct coroutine *task = dequeue();
        task->started = 1;
        task->stack_bottom = 0;
        task->suspended_at = 0;
        task->budget = SLICE_CHECKS;
        worker->task = task;
        unlock_runtime();
        run_coroutine(worker, task);
        lock_runtime();
        worker->task = NULL;
        if (task->suspended_at)
        {
            // FIXME: This stuff barely works 
            // 
            // publish saved stack only after returning it to the scheduler stack
            task->stack_bottom = task->suspended_at;
            if (!task->waiting)
            {
                enqueue(task);
                provision_worker();
            }
        }
        else
            retire_coroutine(task);
    }
    unlock_runtime();
#ifdef _WIN32
    ConvertFiberToThread();
    return 0;
#endif
}

#ifndef _WIN32
// clone changes the child stack pointer. The child enters C on its own stack.
static __attribute__((naked, noinline)) long start_thread(uintptr_t *stack, int *tid)
{
    __asm__ volatile(
        "movq %rsi, %rdx\n\tmovq %rsi, %r10\n\tmovq %rdi, %rsi\n\t"
        "movl $0x350f00, %edi\n\tmovl $56, %eax\n\txorl %r8d, %r8d\n\tsyscall\n\t"
        "testq %rax, %rax\n\tjz 1f\n\tretq\n"
        "1:\tmovq (%rsp), %rdi\n\tcall worker_entry\n\t"
        "xorl %edi, %edi\n\tmovl $60, %eax\n\tsyscall\n\tud2"
    );
}
#endif

static void provision_worker(void)
{
    if (!ready || active_workers >= worker_limit)
        return;
    active_workers++;
    if (idle)
    {
        wake_worker();
        return;
    }

    struct worker *worker = map_pages(sizeof(*worker));
    if (!worker)
        out_of_memory();
    worker->self = worker;
    worker->next = workers;
    workers = worker;
    init_signal(&worker->wake);
#ifdef _WIN32
    worker->handle = CreateThread(NULL, 0, worker_entry, worker, 0, NULL);
    if (!worker->handle)
        out_of_memory();
#else
    worker->mapping = allocate_stack();
    uintptr_t *stack = (uintptr_t *)((char *)worker->mapping + COROUTINE_STACK + STACK_GUARD) - 2;
    stack[0] = (uintptr_t)worker;
    if (start_thread(stack, &worker->tid) < 0)
        out_of_memory();
#endif
}

static struct coroutine *allocate_task(void)
{
    if (!free_tasks)
    {
        enum { TASKS_PER_SLAB = 32 };
        struct coroutine *slab = map_pages(sizeof(*slab) * TASKS_PER_SLAB);
        if (!slab)
            out_of_memory();
        for (int i = 0; i < TASKS_PER_SLAB; i++)
        {
            slab[i].next = free_tasks;
            free_tasks = &slab[i];
        }
    }
    struct coroutine *task = free_tasks;
    free_tasks = task->next;
    kyoto_memzero(task, sizeof(*task));
    return task;
}

KYOTO_ABI void kyoto_subscribe_main(int enabled)
{
    lock_runtime();
    if (enabled && !main_coroutine.subscribed)
    {
        main_coroutine.subscribed = 1;
        subscriptions++;
    }
    unlock_runtime();
}

static void spawn_call(const uintptr_t *arguments, size_t count, int recover_panic, int subscribed)
{
    lock_runtime();
    if (!worker_limit)
    {
        worker_limit = processor_count();
        init_signal(&drained);
    }

    struct coroutine *task = allocate_task();
    task->id = ++last_coroutine_id; // Assigned under runtime_lock, even on slab reuse.
    task->count = count;
    task->call = (cleanup_fn)arguments[count];
    task->recover_panic = recover_panic;
    task->subscribed = subscribed;
    subscriptions += subscribed;
    running_tasks++;
    for (size_t i = 0; i < count; i++)
        task->args[i] = arguments[count - 1 - i];
    task->next = live;
    task->live_link = &live;
    live->live_link = &task->next;
    live = task;
    enqueue(task);
    provision_worker();
    unlock_runtime();
}

KYOTO_ABI void kyoto_spawn(const uintptr_t *arguments, size_t count)
{
    spawn_call(arguments, count, 0, 0);
}

// Generated Kyoto functions carry a listener flag immediately before the entry PC.
// Native embedders use kyoto_spawn and need no such metadata.
KYOTO_ABI void kyoto_spawn_function(const uintptr_t *arguments, size_t count)
{
    const unsigned char *entry = (const unsigned char *)arguments[count];
    spawn_call(arguments, count, 0, entry[-1]);
}

KYOTO_ABI void kyoto_spawn_recover(const uintptr_t *arguments, size_t count)
{
    spawn_call(arguments, count, 1, 0);
}

KYOTO_ABI int64_t kyoto_drain(int64_t status)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    lock_runtime();
    main_coroutine.stack_bottom = (uintptr_t)roots;
    draining = 1;
    subscriptions -= main_coroutine.subscribed;
    while (running_tasks)
    {
        if (running_tasks == parked_listeners)
        {
            while (listeners)
            {
                struct coroutine *listener = listeners;
                listeners = listener->next_waiting;
                listener->closing = 1;
                parked_listeners--;
                wake_waiter(listener);
            }
            listeners_tail = &listeners;
        }
        wait_signal(&drained);
    }
    resume_thread_locked(&main_coroutine);
    stopping = 1;
    while (idle)
        wake_worker();
    unlock_runtime();

    if (events)
    {
        report_unread();
        status = 1;
    }

    // Join before the executable exits or releases a native worker's stack.
    while (workers)
    {
        struct worker *worker = workers;
        workers = worker->next;
#ifdef _WIN32
        WaitForSingleObject(worker->handle, UINT32_MAX);
        CloseHandle(worker->handle);
        CloseHandle(worker->wake.event);
#else
        int tid;
        while ((tid = __atomic_load_n(&worker->tid, __ATOMIC_ACQUIRE)) != 0)
            futex(&worker->tid, 0, tid); // Kernel's CLONE_CHILD_CLEARTID wake is shared.
        unmap_pages(worker->mapping, COROUTINE_STACK + STACK_GUARD);
#endif
        unmap_pages(worker, sizeof(*worker));
    }
#ifdef _WIN32
    if (worker_limit)
        CloseHandle(drained.event);
    if (main_wait_initialized)
        CloseHandle(main_worker.wake.event);
#endif
    return status;
}
