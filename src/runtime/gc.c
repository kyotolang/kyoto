#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
__declspec(dllimport) void *VirtualAlloc(void *, size_t, unsigned long, unsigned long);
__declspec(dllimport) int VirtualFree(void *, size_t, unsigned long);
__declspec(dllimport) void *GetStdHandle(unsigned long);
__declspec(dllimport) int WriteFile(void *, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) const uint16_t *GetCommandLineW(void);
__declspec(dllimport) __attribute__((noreturn)) void ExitProcess(unsigned int);
__declspec(dllimport) void *CreateThread(void *, size_t, unsigned long (*)(void *), void *, unsigned long, unsigned long *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) void Sleep(unsigned long);
__declspec(dllimport) unsigned long TlsAlloc(void);
__declspec(dllimport) void *TlsGetValue(unsigned long);
__declspec(dllimport) int TlsSetValue(unsigned long, void *);
__declspec(dllimport) void GetCurrentThreadStackLimits(uintptr_t *, uintptr_t *);
// The bootstrap uses SysV internally. Clang bridges calls to imported Win32 functions.
#define KYOTO_ABI __attribute__((sysv_abi))
#define ROOT_ATTRIBUTE
#else
#define KYOTO_ABI
#define ROOT_ATTRIBUTE __attribute__((weak))
#endif

// Bootstrap collector for parallel x86-64 Kyoto programs.
// Heap objects never move; possible pointer-shaped integers can retain garbage.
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

struct coroutine
{
    struct coroutine *self;
    uintptr_t stack_top;
    uintptr_t stack_bottom; // Nonzero while parked for GC.
    struct kyoto_frame *frame;
    struct coroutine *next;
    cleanup_fn call;
    uintptr_t args[6];
    int started;
#ifdef _WIN32
    void *handle;
#else
    void *mapping;
    int tid;
#endif
};

static struct coroutine main_coroutine = { .self = &main_coroutine, .started = 1 };
static struct coroutine *live = &main_coroutine;
static struct coroutine *retired;
static int runtime_lock;
int __kyoto_gc_requested;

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

static struct coroutine *current(void)
{
#ifdef _WIN32
    return TlsGetValue(task_slot);
#else
    struct coroutine *task;
    __asm__ volatile("movq %%gs:0, %0" : "=r"(task));
    return task;
#endif
}

static void block_thread(struct coroutine *task, const void *bottom)
{
    lock_runtime();
    task->stack_bottom = (uintptr_t)bottom;
    unlock_runtime();
}

static void resume_thread_locked(struct coroutine *task)
{
    while (__atomic_load_n(&__kyoto_gc_requested, __ATOMIC_RELAXED))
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
    register long result __asm__("rax") = args[count];
    register long arg4 __asm__("r10") = count > 3 ? args[count - 4] : 0;
    register long arg5 __asm__("r8") = count > 4 ? args[count - 5] : 0;
    register long arg6 __asm__("r9") = count > 5 ? args[count - 6] : 0;
    __asm__ volatile("syscall" : "+a"(result)
                     : "D"(count > 0 ? args[count - 1] : 0), "S"(count > 1 ? args[count - 2] : 0),
                       "d"(count > 2 ? args[count - 3] : 0), "r"(arg4), "r"(arg5), "r"(arg6)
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

static void mark(uintptr_t candidate)
{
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

static void set_current(struct coroutine *task)
{
#ifdef _WIN32
    if (!TlsSetValue(task_slot, task))
        out_of_memory();
#else
    register long result __asm__("rax") = 158; // arch_prctl
    __asm__ volatile("syscall" : "+a"(result) : "D"(0x1001L), "S"(task)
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
    set_current(&main_coroutine);
    stack_top = (uintptr_t)top;
    main_coroutine.stack_top = stack_top;
}

// The lock protects the heap and each thread's published stack bounds.
static void collect_locked(struct coroutine *collector, const void *bottom)
{
    collector->stack_bottom = (uintptr_t)bottom;
    __atomic_store_n(&__kyoto_gc_requested, 1, __ATOMIC_RELEASE);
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
#ifndef _WIN32
    if (__kyoto_global_roots_start && __kyoto_global_roots_end)
#endif
        for (uintptr_t **root = __kyoto_global_roots_start; root < __kyoto_global_roots_end; root++)
            mark(**root);
    for (struct coroutine *task = live; task; task = task->next)
    {
        for (int i = 0; i < 6; i++)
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
    __atomic_store_n(&__kyoto_gc_requested, 0, __ATOMIC_RELEASE);
}

KYOTO_ABI void kyoto_poll(void)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    task->stack_bottom = (uintptr_t)roots;
    resume_thread_locked(task);
    unlock_runtime();
}

KYOTO_ABI void gc_collect(void)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    if (__atomic_load_n(&__kyoto_gc_requested, __ATOMIC_RELAXED))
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
    uintptr_t args[6];
};

// The compiler links one of these records into the stack for each Kyoto call.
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
    if (__atomic_load_n(&__kyoto_gc_requested, __ATOMIC_ACQUIRE))
        kyoto_poll();
}

#ifndef _WIN32
enum { COROUTINE_STACK = 1024 * 1024, STACK_GUARD = 4096 };
#endif

// On Linux the kernel clears tid when it has finished using the thread stack.
static void reap_threads(void)
{
    struct coroutine **link = &retired;
    while (*link)
    {
        struct coroutine *task = *link;
#ifndef _WIN32
        if (__atomic_load_n(&task->tid, __ATOMIC_ACQUIRE))
        {
            link = &task->next;
            continue;
        }
        unmap_pages(task->mapping, COROUTINE_STACK + STACK_GUARD);
#else
        CloseHandle(task->handle);
#endif
        *link = task->next;
        unmap_pages(task, sizeof(*task));
    }
}

#ifdef _WIN32
static unsigned long coroutine_entry(void *context)
#else
__attribute__((used, noinline)) static void coroutine_entry(struct coroutine *task)
#endif
{
#ifdef _WIN32
    struct coroutine *task = context;
    uintptr_t low;
    GetCurrentThreadStackLimits(&low, &task->stack_top);
#endif
    set_current(task);
    lock_runtime();
    resume_thread_locked(task);
    task->started = 1;
    unlock_runtime();

    task->call(task->args[0], task->args[1], task->args[2],
               task->args[3], task->args[4], task->args[5]);

    lock_runtime();
    struct coroutine **link = &live;
    while (*link != task)
        link = &(*link)->next;
    *link = task->next;
    task->next = retired;
    retired = task;
    unlock_runtime();
#ifdef _WIN32
    return 0;
#endif
}

#ifndef _WIN32
// clone changes the child stack pointer, so its first instructions use neither
// the parent's call frame nor the C library's thread-local storage.
static __attribute__((naked, noinline)) long start_thread(uintptr_t *stack, int *tid)
{
    __asm__ volatile(
        "movq %rsi, %rdx\n\tmovq %rsi, %r10\n\tmovq %rdi, %rsi\n\t"
        "movl $0x350f00, %edi\n\tmovl $56, %eax\n\txorl %r8d, %r8d\n\tsyscall\n\t"
        "testq %rax, %rax\n\tjz 1f\n\tretq\n"
        "1:\tmovq (%rsp), %rdi\n\tcall coroutine_entry\n\t"
        "xorl %edi, %edi\n\tmovl $60, %eax\n\tsyscall\n\tud2"
    );
}
#endif

KYOTO_ABI void kyoto_spawn(const uintptr_t *arguments, size_t count)
{
    struct coroutine *task = map_pages(sizeof(*task));
    if (!task)
        out_of_memory();
    task->self = task;
    task->call = (cleanup_fn)arguments[count];
    for (size_t i = 0; i < count; i++)
        task->args[i] = arguments[count - 1 - i];

#ifndef _WIN32
    task->mapping = map_pages(COROUTINE_STACK + STACK_GUARD);
    if (!task->mapping)
        out_of_memory();
    register long protect __asm__("rax") = 10;
    __asm__ volatile("syscall" : "+a"(protect)
                     : "D"(task->mapping), "S"((long)STACK_GUARD), "d"(0L)
                     : "rcx", "r11", "memory");
    if (protect != 0)
        out_of_memory();
    task->stack_top = (uintptr_t)task->mapping + COROUTINE_STACK + STACK_GUARD;
    uintptr_t *stack = (uintptr_t *)task->stack_top - 2;
    stack[0] = (uintptr_t)task;
#endif

    lock_runtime();
    reap_threads();
    task->next = live;
    live = task;
#ifdef _WIN32
    task->handle = CreateThread(NULL, 0, coroutine_entry, task, 0, NULL);
    if (!task->handle)
        out_of_memory();
#else
    if (start_thread(stack, &task->tid) < 0)
        out_of_memory();
#endif
    unlock_runtime();
}

KYOTO_ABI int64_t kyoto_drain(int64_t status)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    lock_runtime();
    task->stack_bottom = (uintptr_t)roots;
    for (;;)
    {
        reap_threads();
        if (live == &main_coroutine && !retired)
            break;
        unlock_runtime();
        yield_thread();
        lock_runtime();
    }
    resume_thread_locked(task);
    unlock_runtime();
    return status;
}

KYOTO_ABI void kyoto_defer(const uintptr_t *arguments, size_t count)
{
    struct cleanup *entry = gc_alloc(sizeof(*entry));
    entry->call = (cleanup_fn)arguments[count];
    for (size_t i = 0; i < 6; i++)
        entry->args[i] = i < count ? arguments[count - 1 - i] : 0;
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
        entry->call(entry->args[0], entry->args[1], entry->args[2],
                    entry->args[3], entry->args[4], entry->args[5]);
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

struct kyoto_string
{
    const char *data;
    int64_t size;
};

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
    panic_write("panic: ");
    kyoto_io_write(2, message->data, message->size);
    panic_write("\n");
    struct coroutine *task = current();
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
