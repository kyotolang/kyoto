// Runtime-side GC bridge. Backends see roots as machine words, never workers.
static size_t reclaimed;
extern uintptr_t *__kyoto_global_roots_start[] ROOT_ATTRIBUTE;
extern uintptr_t *__kyoto_global_roots_end[] ROOT_ATTRIBUTE;

static void enumerate_roots(gc_visit_fn visit)
{
#ifndef _WIN32
    if (__kyoto_global_roots_start && __kyoto_global_roots_end)
#endif
        for (uintptr_t **root = __kyoto_global_roots_start; root < __kyoto_global_roots_end; root++)
            visit(**root);
    visit((uintptr_t)events);
    for (struct coroutine *task = live; task; task = task->next)
    {
        visit((uintptr_t)task->event);
        for (size_t i = 0; i < task->count; i++)
            visit(task->args[i]);
        for (uintptr_t p = task->stack_bottom; p && p + sizeof(uintptr_t) <= task->stack_top; p += sizeof(uintptr_t))
            visit(*(uintptr_t *)p);
    }
}

KYOTO_ABI void gc_init(void *top)
{
#ifdef _WIN32
    task_slot = TlsAlloc();
    if (task_slot == UINT32_MAX)
        out_of_memory();
#endif
    set_current_worker(&main_worker);
    main_coroutine.stack_top = (uintptr_t)top;
}

static void collect_locked(struct coroutine *collector, const void *bottom)
{
    collector->stack_bottom = (uintptr_t)bottom;
    __atomic_fetch_or(&__kyoto_poll_flags, GC_REQUESTED, __ATOMIC_RELEASE);
    for (;;)
    {
        struct coroutine *task = live;
        while (task && (!task->started || task->stack_bottom))
            task = task->next;
        if (!task)
            break;
        unlock_runtime();
        yield_thread();
        lock_runtime();
    }

    // No worker can mutate a published object or the root set in this interval.
    reclaimed += collector_backend.collect(enumerate_roots);

    collector->stack_bottom = 0;
    __atomic_fetch_and(&__kyoto_poll_flags, ~GC_REQUESTED, __ATOMIC_RELEASE);
}

KYOTO_ABI void gc_collect(void)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    if (__atomic_load_n(&__kyoto_poll_flags, __ATOMIC_RELAXED) & GC_REQUESTED)
    {
        task->stack_bottom = (uintptr_t)roots;
        resume_thread_locked(task);
    }
    else
        collect_locked(task, roots);
    unlock_runtime();
}

KYOTO_ABI size_t gc_reclaimed_count(void)
{
    lock_runtime();
    size_t count = reclaimed;
    unlock_runtime();
    return count;
}

KYOTO_ABI void *gc_alloc(size_t size)
{
    if (!size)
        size = 1;
    void *pending = collector_backend.prepare(size);
    if (!pending)
        out_of_memory();

    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    task->stack_bottom = (uintptr_t)roots;
    resume_thread_locked(task);
    if (collector_backend.should_collect(size))
        collect_locked(task, roots);
    void *payload = collector_backend.publish(pending);
    unlock_runtime();
    return payload;
}
