KYOTO_ABI int64_t kyoto_atomic_load(const int64_t *address)
{
    return __atomic_load_n(address, __ATOMIC_SEQ_CST);
}

KYOTO_ABI int64_t kyoto_atomic_store(int64_t *address, int64_t value)
{
    __atomic_store_n(address, value, __ATOMIC_SEQ_CST);
    return 0;
}

KYOTO_ABI int64_t kyoto_atomic_exchange(int64_t *address, int64_t value)
{
    return __atomic_exchange_n(address, value, __ATOMIC_SEQ_CST);
}

KYOTO_ABI int64_t kyoto_atomic_compare_exchange(int64_t *address, int64_t expected, int64_t value)
{
    return __atomic_compare_exchange_n(address, &expected, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

KYOTO_ABI int64_t kyoto_atomic_fetch_add(int64_t *address, int64_t delta)
{
    return __atomic_fetch_add(address, delta, __ATOMIC_SEQ_CST);
}

enum { PARKING_BUCKETS = 256 };
static struct coroutine *parked[PARKING_BUCKETS];

static struct coroutine **parking_bucket(const int64_t *address, int64_t value)
{
    uint64_t key = (uint64_t)value;
    return &parked[(((uintptr_t)address >> 3) ^ key ^ (key >> 32)) % PARKING_BUCKETS];
}

static int64_t suspend_locked(struct worker *worker, struct coroutine *task, uintptr_t *roots)
{
    task->waiting = 1;

    if (task == &main_coroutine)
    {
        if (!main_wait_initialized)
        {
            init_signal(&main_worker.wake);
            main_wait_initialized = 1;
        }
        task->stack_bottom = (uintptr_t)roots;
        while (task->waiting)
            wait_signal(&main_worker.wake);
        resume_thread_locked(task);
        unlock_runtime();
        return 0;
    }

    task->suspended_at = (uintptr_t)roots;
    unlock_runtime();
    switch_to_scheduler(worker);
    return 0;
}

KYOTO_ABI int64_t kyoto_park_until(const int64_t *address, int64_t value)
{
    uintptr_t roots[6];
    save_thread_roots(roots);
    roots[5] = (uintptr_t)address;
    struct worker *worker = current_worker();
    struct coroutine *task = worker->task;

    // The recheck and registration share the wake lock. A publisher stores
    // the value before notifying, so this waiter either sees it or is found.
    lock_runtime();
    if (__atomic_load_n(address, __ATOMIC_SEQ_CST) == value)
    {
        unlock_runtime();
        return 0;
    }
    struct coroutine **bucket = parking_bucket(address, value);
    task->wait_address = address;
    task->wait_value = value;
    task->next_waiting = *bucket;
    *bucket = task;
    return suspend_locked(worker, task, roots);
}

static void wake_waiter(struct coroutine *task)
{
    task->next_waiting = NULL;
    task->wait_address = NULL;
    task->waiting = 0;

    if (task == &main_coroutine)
        notify(&main_worker.wake);
    else if (task->stack_bottom)
    {
        // If the switch is still in flight, the worker will enqueue the
        // coroutine after it has saved the stack and returned to the scheduler.
        enqueue(task);
        provision_worker();
    }
}

KYOTO_ABI int64_t kyoto_wake_value(const int64_t *address, int64_t value)
{
    lock_runtime();
    struct coroutine **link = parking_bucket(address, value);
    while (*link)
    {
        struct coroutine *task = *link;
        if (task->wait_address == address && task->wait_value == value)
        {
            *link = task->next_waiting;
            wake_waiter(task);
        }
        else
            link = &task->next_waiting;
    }
    unlock_runtime();
    return 0;
}
