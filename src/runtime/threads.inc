static __attribute__((always_inline)) inline void save_thread_roots(uintptr_t *roots)
{
    __asm__ volatile("movq %%rbx, 0(%0); movq %%r12, 8(%0); movq %%r13, 16(%0);"
                     "movq %%r14, 24(%0); movq %%r15, 32(%0)" : : "r"(roots) : "memory");
}

static void yield_thread(void)
{
#ifdef _WIN32
    Sleep(0);
#else
    register long number __asm__("rax") = 24;
    __asm__ volatile("syscall" : "+a"(number) : : "rcx", "r11", "memory");
#endif
}

static void lock_runtime(void)
{
    while (__atomic_exchange_n(&runtime_lock, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&runtime_lock, __ATOMIC_RELAXED))
            __asm__ volatile("pause");
}

static void unlock_runtime(void)
{
    __atomic_store_n(&runtime_lock, 0, __ATOMIC_RELEASE);
}

static struct worker *current_worker(void)
{
#ifdef _WIN32
    return TlsGetValue(task_slot);
#else
    struct worker *worker;
    __asm__ volatile("movq %%gs:0, %0" : "=r"(worker));
    return worker;
#endif
}

static struct coroutine *current(void) { return current_worker()->task; }

static void block_thread(struct coroutine *task, const void *bottom)
{
    lock_runtime();
    task->stack_bottom = (uintptr_t)bottom;
    if (task != &main_coroutine)
    {
        active_workers--;
        provision_worker();
    }
    unlock_runtime();
}

static void resume_thread_locked(struct coroutine *task)
{
    while (__atomic_load_n(&__kyoto_poll_flags, __ATOMIC_RELAXED) & GC_REQUESTED)
    {
        unlock_runtime();
        yield_thread();
        lock_runtime();
    }
    task->stack_bottom = 0;
}

static void resume_thread(struct coroutine *task)
{
    lock_runtime();
    resume_thread_locked(task);
    if (task != &main_coroutine)
        active_workers++;
    unlock_runtime();
}

static void set_current_worker(struct worker *worker)
{
#ifdef _WIN32
    if (!TlsSetValue(task_slot, worker))
        out_of_memory();
#else
    register long result __asm__("rax") = 158; // arch_prctl
    __asm__ volatile("syscall" : "+a"(result) : "D"(0x1001L), "S"(worker)
                     : "rcx", "r11", "memory"); // ARCH_SET_GS
    if (result)
        out_of_memory();
#endif
}
