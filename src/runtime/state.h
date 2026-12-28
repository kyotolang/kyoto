#pragma once

typedef KYOTO_ABI void (*cleanup_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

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

KYOTO_ABI void kyoto_poll(void);
static void out_of_memory(void);
