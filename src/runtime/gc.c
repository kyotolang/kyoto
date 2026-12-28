#include <stddef.h>
#include <stdint.h>
#include <internal/ast/node.h>

#ifdef _WIN32
int _fltused;
__declspec(dllimport) void *VirtualAlloc(void *, size_t, unsigned long, unsigned long);
__declspec(dllimport) int VirtualFree(void *, size_t, unsigned long);
__declspec(dllimport) void *GetStdHandle(unsigned long);
__declspec(dllimport) unsigned long GetLastError(void);
__declspec(dllimport) int ReadFile(void *, void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) int WriteFile(void *, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) const uint16_t *GetCommandLineW(void);
__declspec(dllimport) __attribute__((noreturn)) void ExitProcess(unsigned int);
__declspec(dllimport) void *CreateThread(void *, size_t, unsigned long (*)(void *), void *, unsigned long, unsigned long *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) void Sleep(unsigned long);
__declspec(dllimport) unsigned long GetActiveProcessorCount(unsigned short);
__declspec(dllimport) void *CreateEventW(void *, int, int, const uint16_t *);
__declspec(dllimport) int SetEvent(void *);
__declspec(dllimport) unsigned long WaitForSingleObject(void *, unsigned long);
__declspec(dllimport) void *ConvertThreadToFiberEx(void *, unsigned long);
__declspec(dllimport) int ConvertFiberToThread(void);
__declspec(dllimport) void *CreateFiberEx(size_t, size_t, unsigned long, void (*)(void *), void *);
__declspec(dllimport) void SwitchToFiber(void *);
__declspec(dllimport) void DeleteFiber(void *);
__declspec(dllimport) unsigned long TlsAlloc(void);
__declspec(dllimport) void *TlsGetValue(unsigned long);
__declspec(dllimport) int TlsSetValue(unsigned long, void *);
__declspec(dllimport) void GetCurrentThreadStackLimits(uintptr_t *, uintptr_t *);
// HACKHACK: just pray that Clang bridges calls to imported Win32 functions.
#define KYOTO_ABI __attribute__((sysv_abi))
#define ROOT_ATTRIBUTE
#else
#define KYOTO_ABI
#define ROOT_ATTRIBUTE __attribute__((weak))
#endif

// bootstrap collector for parallel x86-64 programs.
// heap objects will never move hence possible pointer-ish integers can retain garbage
struct object
{
    struct object *next;
    size_t size;
    unsigned char marked;
    unsigned char data[];
};

static struct object *objects;
static uintptr_t stack_top;
static size_t allocation_requests;
static size_t reclaimed;
extern uintptr_t *__kyoto_global_roots_start[] ROOT_ATTRIBUTE;
extern uintptr_t *__kyoto_global_roots_end[] ROOT_ATTRIBUTE;

typedef KYOTO_ABI void (*cleanup_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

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

static KYOTO_ABI const struct kyoto_string *call_protected(cleanup_fn handler, const uintptr_t *values, size_t count);

struct coroutine
{
    uint64_t id;
    uintptr_t stack_top;
    uintptr_t stack_bottom; // nonzero while parked for GC.
    uintptr_t suspended_at;
    struct kyoto_frame *frame;
    struct panic_boundary *recovery;
    struct coroutine *next;
    struct coroutine **live_link;
    struct coroutine *next_ready;
    struct coroutine *next_waiting;
    const int64_t *wait_address;
    int64_t wait_value;
    cleanup_fn call;
    int recover_panic;
    int subscribed, closing;
    struct panic_event *event;
    size_t count;
    uintptr_t args[MAX_PARAMS];
    int started;
    int waiting;
    unsigned int budget;
    void *fiber;
#ifndef _WIN32
    void *mapping;
#endif
};

struct signal
{
#ifdef _WIN32
    void *event;
#else
    int generation;
#endif
};

struct worker
{
    struct worker *self;
    struct coroutine *task;
    struct worker *next, *next_idle;
    struct signal wake;
    void *fiber;
    int waiting;
#ifdef _WIN32
    void *handle;
#else
    void *mapping;
    int tid;
#endif
};

static struct coroutine main_coroutine = { .id = 1, .started = 1 };
static uint64_t last_coroutine_id = 1;
static struct worker main_worker = { .self = &main_worker, .task = &main_coroutine };
static struct coroutine *live = &main_coroutine;
static struct coroutine *ready, **ready_tail = &ready, *free_tasks;
static struct worker *workers, *idle;
static struct signal drained;
struct kyoto_string
{
    const char *data;
    int64_t size;
};

struct panic_event
{
    // The first three words match the built-in panic_event layout.
    const struct kyoto_string *message;
    const struct kyoto_string *stack_trace;
    uint64_t coroutine_id;
    struct panic_event *next;
    struct kyoto_string trace;
    char bytes[];
};
static struct panic_event *events, **events_tail = &events;
static struct coroutine *listeners, **listeners_tail = &listeners;
static size_t subscriptions, running_tasks, parked_listeners;
static int draining;
static void wake_waiter(struct coroutine *task);
static void report_unread(void);
// The main thread runs main directly. Blocked and idle workers do not consume a pool slot.
static unsigned int worker_limit, active_workers;
static int stopping, main_wait_initialized;
static int runtime_lock;
enum { GC_REQUESTED = 1, WORK_READY = 2, SLICE_CHECKS = 1024 };
int __kyoto_poll_flags;

static void provision_worker(void);

#ifdef _WIN32
static unsigned long task_slot;
#endif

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

static int64_t write_bytes(int64_t stream, const void *data, int64_t length)
{
#ifdef _WIN32
    if ((stream != 1 && stream != 2) || length < 0)
        return -1;
    if (!length)
        return 0;
    unsigned long written;
    unsigned long count = length > UINT32_MAX ? UINT32_MAX : (unsigned long)length;
    void *handle = GetStdHandle(stream == 1 ? (unsigned long)-11 : (unsigned long)-12);
    return WriteFile(handle, data, count, &written, NULL) ? (int64_t)written : -1;
#else
    register long write_number __asm__("rax") = 1;
    __asm__ volatile("syscall" : "+a"(write_number) : "D"(stream), "S"(data), "d"(length)
                     : "rcx", "r11", "memory");
    return write_number;
#endif
}

KYOTO_ABI int64_t kyoto_io_read(int64_t stream, void *data, int64_t length)
{
    if (stream != 0 || length < 0)
        return -1;
    uintptr_t roots[6];
    save_thread_roots(roots);
    roots[5] = (uintptr_t)data;
    struct coroutine *task = current();
    block_thread(task, roots);
#ifdef _WIN32
    unsigned long received;
    unsigned long count = length > UINT32_MAX ? UINT32_MAX : (unsigned long)length;
    int success = ReadFile(GetStdHandle((unsigned long)-10), data, count, &received, NULL);
    int64_t result = success ? (int64_t)received : (GetLastError() == 109 ? 0 : -1); // ERROR_BROKEN_PIPE
#else
    long result;
    do
    {
        __asm__ volatile("syscall" : "=a"(result) : "0"(0L), "D"(stream), "S"(data), "d"(length)
                         : "rcx", "r11", "memory");
    } while (result == -4); // EINTR
#endif
    resume_thread(task);
    return result;
}

KYOTO_ABI int64_t kyoto_io_write(int64_t stream, const void *data, int64_t length)
{
    uintptr_t roots[6];
    save_thread_roots(roots);
    roots[5] = (uintptr_t)data;
    struct coroutine *task = current();
    block_thread(task, roots);
    int64_t result = write_bytes(stream, data, length);
    resume_thread(task);
    return result;
}

#ifndef _WIN32
KYOTO_ABI int64_t kyoto_syscall(const uintptr_t *args, size_t count)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    block_thread(task, roots);
    uintptr_t values[6];
    for (size_t i = 0; i < 6; i++)
        values[i] = i < count ? args[count - 1 - i] : 0;
    register uintptr_t arg4 __asm__("r10") = values[3];
    register uintptr_t arg5 __asm__("r8") = values[4];
    register uintptr_t arg6 __asm__("r9") = values[5];
    int64_t result;
    __asm__ volatile("syscall" : "=a"(result)
                     : "0"(args[count]), "D"(values[0]), "S"(values[1]), "d"(values[2]),
                       "r"(arg4), "r"(arg5), "r"(arg6)
                     : "rcx", "r11", "memory");
    resume_thread(task);
    return result;
}
#endif

KYOTO_ABI __attribute__((noreturn)) void kyoto_io_exit(int64_t code)
{
#ifdef _WIN32
    ExitProcess((unsigned int)code);
#else
    register long number __asm__("rax") = 231; // exit_group
    __asm__ volatile("syscall" : "+a"(number) : "D"(code) : "rcx", "r11", "memory");
    __builtin_unreachable();
#endif
}

static void runtime_error(const char *message, size_t length)
{
    write_bytes(2, message, (int64_t)length);
    kyoto_io_exit(1);
}

static void out_of_memory(void)
{
    static const char message[] = "Kyoto: out of memory\n";
    runtime_error(message, sizeof(message) - 1);
}

static void invalid_union(void)
{
    static const char message[] = "Kyoto: wrong union variant\n";
    runtime_error(message, sizeof(message) - 1);
}

static void *map_pages(size_t size)
{
#ifdef _WIN32
    return VirtualAlloc(NULL, size, 0x3000, 0x04); // MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE
#else
    register long number __asm__("rax") = 9;
    register long address __asm__("rdi") = 0;
    register long length __asm__("rsi") = (long)size;
    register long protection __asm__("rdx") = 3;
    register long flags __asm__("r10") = 0x22;
    register long fd __asm__("r8") = -1;
    register long offset __asm__("r9") = 0;
    __asm__ volatile("syscall" : "+a"(number) : "D"(address), "S"(length),
                                                "d"(protection), "r"(flags), "r"(fd), "r"(offset) : "rcx", "r11", "memory");
    return number < 0 && number >= -4095 ? NULL : (void *)number;
#endif
}

static void unmap_pages(void *address, size_t size)
{
#ifdef _WIN32
    VirtualFree(address, 0, 0x8000); // MEM_RELEASE
#else
    register long number __asm__("rax") = 11;
    __asm__ volatile("syscall" : "+a"(number) : "D"(address), "S"((long)size)
                     : "rcx", "r11", "memory");
#endif
}

// Conservative scans visit every word of source buffers. Discard words
// outside the current heap before looking up a possible interior pointer.
static uintptr_t heap_low, heap_high;

static void mark(uintptr_t candidate)
{
    if (candidate < heap_low || candidate >= heap_high)
        return;
    for (struct object *item = objects; item; item = item->next)
    {
        uintptr_t begin = (uintptr_t)item->data;
        if (candidate < begin || candidate - begin >= item->size)
            continue;
        if (item->marked)
            return;
        item->marked = 1;
        for (size_t offset = 0; offset + sizeof(uintptr_t) <= item->size; offset += sizeof(uintptr_t))
            mark(*(uintptr_t *)(item->data + offset));
        return;
    }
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

KYOTO_ABI void gc_init(void *top)
{
#ifdef _WIN32
    task_slot = TlsAlloc();
    if (task_slot == UINT32_MAX)
        out_of_memory();
#endif
    set_current_worker(&main_worker);
    stack_top = (uintptr_t)top;
    main_coroutine.stack_top = stack_top;
}

// Definitely not the best pile of code I've made in my life.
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

    allocation_requests = 0;
    heap_low = UINTPTR_MAX;
    heap_high = 0;
    for (struct object *item = objects; item; item = item->next)
    {
        uintptr_t begin = (uintptr_t)item->data;
        if (begin < heap_low)
            heap_low = begin;
        if (begin + item->size > heap_high)
            heap_high = begin + item->size;
    }
#ifndef _WIN32
    if (__kyoto_global_roots_start && __kyoto_global_roots_end)
#endif
        for (uintptr_t **root = __kyoto_global_roots_start; root < __kyoto_global_roots_end; root++)
            mark(**root);
    mark((uintptr_t)events);
    for (struct coroutine *task = live; task; task = task->next)
    {
        mark((uintptr_t)task->event);
        for (size_t i = 0; i < task->count; i++)
            mark(task->args[i]);
        for (uintptr_t p = task->stack_bottom; p && p + sizeof(uintptr_t) <= task->stack_top; p += sizeof(uintptr_t))
            mark(*(uintptr_t *)p);
    }

    struct object **link = &objects;
    while (*link)
    {
        struct object *item = *link;
        if (item->marked)
        {
            item->marked = 0;
            link = &item->next;
        }
        else
        {
            *link = item->next;
            reclaimed++;
            unmap_pages(item, offsetof(struct object, data) + item->size);
        }
    }
    collector->stack_bottom = 0;
    __atomic_fetch_and(&__kyoto_poll_flags, ~GC_REQUESTED, __ATOMIC_RELEASE);
}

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
    if (size > (size_t)-1 - offsetof(struct object, data))
        out_of_memory();
    struct object *item = map_pages(offsetof(struct object, data) + (size ? size : 1));
    if (!item)
        out_of_memory();

    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    task->stack_bottom = (uintptr_t)roots;
    resume_thread_locked(task);
    if (++allocation_requests >= 64)
        collect_locked(task, roots);
    item->next = objects;
    item->size = size ? size : 1;
    item->marked = 0;
    objects = item;
    unlock_runtime();
    return item->data;
}

KYOTO_ABI void *gc_clone(const void *source, size_t size)
{
    unsigned char *copy = gc_alloc(size);
    const unsigned char *bytes = source;
    for (size_t i = 0; i < size; i++)
        copy[i] = bytes[i];
    return copy;
}

KYOTO_ABI void *gc_alloc_items(int64_t count, size_t item_size)
{
    if (count < 0 || (uint64_t)count > SIZE_MAX / item_size)
        out_of_memory();
    return gc_alloc((size_t)count * item_size);
}

KYOTO_ABI void *kyoto_memmove(void *destination, const void *source, size_t count)
{
    void *result = destination;
    if (!count || destination == source)
        return result;

    uintptr_t dst = (uintptr_t)destination, src = (uintptr_t)source;
    if (dst > src && dst - src < count)
    {
        dst += count - 1;
        src += count - 1;
        __asm__ volatile("std\n\trep movsb\n\tcld" : "+D"(dst), "+S"(src), "+c"(count) : : "memory", "cc");
    }
    else
        __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(count) : : "memory");
    return result;
}

KYOTO_ABI void *kyoto_memzero(void *destination, size_t count)
{
    void *result = destination;
    __asm__ volatile("rep stosb" : "+D"(destination), "+c"(count) : "a"(0) : "memory");
    return result;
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

static void panic_write(const char *text)
{
    int64_t size = 0;
    while (text[size])
        size++;
    kyoto_io_write(2, text, size);
}

KYOTO_ABI int64_t kyoto_test_result(int64_t result, int64_t boolean)
{
    if (boolean)
    {
        if (result)
            return 0;
        panic_write("returned false (expected true)\n");
        return 1;
    }
    if (!result)
        return 0;

    char number[21];
    char *end = number + sizeof(number), *digit = end;
    uint64_t value = result < 0 ? 0 - (uint64_t)result : (uint64_t)result;
    do
    {
        *--digit = '0' + value % 10;
        value /= 10;
    } while (value);
    if (result < 0)
        *--digit = '-';
    panic_write("returned ");
    kyoto_io_write(2, digit, end - digit);
    panic_write(" (expected 0)\n");
    return 1;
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

union number64 { uint64_t bits; double value; };
union number32 { uint32_t bits; float value; };

KYOTO_ABI uint64_t kyoto_numeric_cast(uint64_t bits, int from, int to)
{
    double value;
    if (from == TYPE_F32)
        value = (union number32){.bits = (uint32_t)bits}.value;
    else if (from == TYPE_F64)
        value = (union number64){.bits = bits}.value;
    else if (from == TYPE_U64)
    {
        if (to == TYPE_F32)
            return (union number32){.value = (float)bits}.bits;
        value = (double)bits;
    }
    else
    {
        if (to == TYPE_F32)
            return (union number32){.value = (float)(int64_t)bits}.bits;
        value = (double)(int64_t)bits;
    }
    if (to == TYPE_F32)
        return (union number32){.value = (float)value}.bits;
    return (union number64){.value = value}.bits;
}

#define NUMERIC_COMPARISONS(left, right) \
    case A_EQ: return (left) == (right); \
    case A_NE: return (left) != (right); \
    case A_LT: return (left) < (right); \
    case A_LE: return (left) <= (right); \
    case A_GT: return (left) > (right); \
    case A_GE: return (left) >= (right)

#define FLOAT_OPERATIONS(left, right, repr) \
    case A_ADD: return (union repr){.value = (left) + (right)}.bits; \
    case A_SUBTRACT: return (union repr){.value = (left) - (right)}.bits; \
    case A_MULTIPLY: return (union repr){.value = (left) * (right)}.bits; \
    case A_DIVIDE: return (union repr){.value = (left) / (right)}.bits

KYOTO_ABI uint64_t kyoto_numeric_binary(uint64_t left, uint64_t right, int op, int type)
{
    if (type == TYPE_F32)
    {
        float a = (union number32){.bits = (uint32_t)left}.value;
        float b = (union number32){.bits = (uint32_t)right}.value;
        switch (op) { NUMERIC_COMPARISONS(a, b); FLOAT_OPERATIONS(a, b, number32); }
    }
    else if (type == TYPE_F64)
    {
        double a = (union number64){.bits = left}.value;
        double b = (union number64){.bits = right}.value;
        switch (op) { NUMERIC_COMPARISONS(a, b); FLOAT_OPERATIONS(a, b, number64); }
    }
    else
    {
        switch (op)
        {
            NUMERIC_COMPARISONS(left, right);
        case A_DIVIDE: return left / right;
        case A_MODULO: return left % right;
        }
    }
    __builtin_unreachable();
}

KYOTO_ABI struct kyoto_string *kyoto_format_float(uint64_t bits, int type)
{
    double value = type == TYPE_F32 ? (union number32){.bits = (uint32_t)bits}.value :
                                    (union number64){.bits = bits}.value;
    uint64_t raw = (union number64){.value = value}.bits;
    char bytes[40];
    int length = 0;
    if ((raw >> 63) && value == value)
        bytes[length++] = '-';
    if (value != value)
    {
        bytes[length++] = 'n'; bytes[length++] = 'a'; bytes[length++] = 'n';
    }
    else if ((raw & UINT64_C(0x7fffffffffffffff)) == UINT64_C(0x7ff0000000000000))
    {
        bytes[length++] = 'i'; bytes[length++] = 'n'; bytes[length++] = 'f';
    }
    else if (value == 0)
        bytes[length++] = '0';
    else
    {
        if (value < 0)
            value = -value;
        int exponent = 0;
        while (value >= 10) { value /= 10; exponent++; }
        while (value < 1) { value *= 10; exponent--; }
        uint64_t scale = type == TYPE_F32 ? UINT64_C(1000000) : UINT64_C(100000000000000);
        uint64_t rounded = (uint64_t)(value * (double)scale + 0.5);
        if (rounded == 10 * scale) { rounded /= 10; exponent++; }
        char digits[16];
        int count = 0;
        while (scale)
        {
            digits[count++] = '0' + rounded / scale;
            rounded %= scale;
            scale /= 10;
        }
        while (count > 1 && digits[count - 1] == '0') count--;

        if (exponent < -4 || exponent >= count + 4)
        {
            bytes[length++] = digits[0];
            if (count > 1)
                bytes[length++] = '.';
            for (int i = 1; i < count; i++) bytes[length++] = digits[i];
            bytes[length++] = 'e';
            if (exponent < 0) { bytes[length++] = '-'; exponent = -exponent; }
            if (exponent >= 100) bytes[length++] = '0' + exponent / 100;
            if (exponent >= 10) bytes[length++] = '0' + (exponent / 10) % 10;
            bytes[length++] = '0' + exponent % 10;
        }
        else
        {
            for (int i = exponent < 0 ? exponent : 0; i < count || i <= exponent; i++)
            {
                bytes[length++] = i < 0 || i >= count ? '0' : digits[i];
                if (i == exponent && i + 1 < count)
                    bytes[length++] = '.';
            }
        }
    }
    struct kyoto_string *result = gc_alloc(sizeof(*result) + length);
    char *data = (char *)(result + 1);
    for (int i = 0; i < length; i++) data[i] = bytes[i];
    result->data = data;
    result->size = length;
    return result;
}

struct panic_boundary
{
    uintptr_t registers[9];
    struct panic_boundary *previous;
    struct kyoto_frame *frame;
    const struct kyoto_string *volatile message;
};

KYOTO_ABI void *gc_union_new(int64_t tag, uintptr_t payload);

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

KYOTO_ABI struct kyoto_string *kyoto_describe(uintptr_t identity, const struct kyoto_string *name)
{
    static const char digits[] = "0123456789abcdef";
    uint32_t hash = (uint32_t)(identity ^ (identity >> 32));
    hash ^= hash >> 16;
    hash *= UINT32_C(0x7feb352d);
    hash ^= hash >> 15;
    char hex[8];
    unsigned int count = 0;
    do
    {
        hex[count++] = digits[hash & 15];
        hash >>= 4;
    } while (hash);

    struct kyoto_string *description = gc_alloc(sizeof(*description) + name->size + 1 + count);
    char *bytes = (char *)(description + 1);
    for (int64_t i = 0; i < name->size; i++)
        bytes[i] = name->data[i];
    bytes[name->size] = '@';
    for (unsigned int i = 0; i < count; i++)
        bytes[name->size + 1 + i] = hex[count - 1 - i];
    description->data = bytes;
    description->size = name->size + 1 + count;
    return description;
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

KYOTO_ABI int64_t kyoto_test_index(void)
{
#ifdef _WIN32
    // The host appends the test number as the last argument.
    const uint16_t *command = GetCommandLineW(), *end = command;
    while (*end)
        end++;
    int quoted = end > command && end[-1] == '"';
    if (quoted)
        end--;
    const uint16_t *arg = end;
    while (arg > command && arg[-1] >= '0' && arg[-1] <= '9')
        arg--;
    if (arg - command <= quoted || (quoted && arg[-1] != '"') || arg[-1 - quoted] != ' ')
        return 0;
#else
    const uintptr_t *initial_stack = (const uintptr_t *)stack_top;
    if (initial_stack[0] != 2)
        return 0;
    const char *arg = (const char *)initial_stack[2];
    const char *end = arg;
    while (*end)
        end++;
#endif
    int64_t index = 0;
    for (; arg < end; arg++)
    {
        if (*arg < '0' || *arg > '9' || index > 999999)
            return 0;
        index = index * 10 + *arg - '0';
    }
    return index;
}

KYOTO_ABI void *gc_union_new(int64_t tag, uintptr_t payload)
{
    uintptr_t *value = gc_alloc(2 * sizeof(uintptr_t));
    value[0] = (uintptr_t)tag;
    value[1] = payload;
    return value;
}

KYOTO_ABI uintptr_t gc_union_get(const void *value, int64_t tag)
{
    if (!value || ((const uintptr_t *)value)[0] != (uintptr_t)tag)
        invalid_union();
    return ((const uintptr_t *)value)[1];
}
