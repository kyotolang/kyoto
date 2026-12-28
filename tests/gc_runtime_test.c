#define _GNU_SOURCE
#include <sched.h>
#include <stddef.h>
#include <stdint.h>
#include <unistd.h>

void gc_init(void *top);
void *gc_alloc(size_t size);
size_t gc_reclaimed_count(void);
void kyoto_spawn(const uintptr_t *arguments, size_t count);
int64_t kyoto_drain(int64_t status);
void kyoto_poll(void);
int64_t kyoto_syscall(const uintptr_t *arguments, size_t count);

static int ready, finish, received;
static int cooperative;

static void worker(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&finish, __ATOMIC_ACQUIRE))
    {
        if (cooperative)
            kyoto_poll();
        __asm__ volatile("pause");
    }
}

static void pipe_call(uintptr_t fd, uintptr_t write, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f)
{
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    unsigned char byte = write ? 42 : 0;
    const uintptr_t arguments[] = { 1, (uintptr_t)&byte, fd, write };
    if (kyoto_syscall(arguments, 3) == 1 && !write)
        __atomic_store_n(&received, byte, __ATOMIC_RELEASE);
}

int main(void)
{
    uintptr_t top;
    gc_init((void *)((uintptr_t)&top + 1024));
    for (int i = 0; i < 512; i++)
    {
        if (!gc_alloc(64))
            return 1;
    }
    if (!gc_reclaimed_count())
        return 2;

    const uintptr_t call[] = { (uintptr_t)worker };
    cpu_set_t available;
    cooperative = sched_getaffinity(0, sizeof(available), &available) != 0 || CPU_COUNT(&available) < 2;
    kyoto_spawn(call, 0);
    kyoto_spawn(call, 0);
    // With multiple CPUs both callbacks must start without polling. With one,
    // polling must let the second callback run while the first is unfinished.
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != 2)
        __asm__ volatile("pause");
    __atomic_store_n(&finish, 1, __ATOMIC_RELEASE);

    int pipe_fds[2];
    if (pipe(pipe_fds))
        return 3;
    const uintptr_t read_call[] = { 0, pipe_fds[0], (uintptr_t)pipe_call };
    const uintptr_t write_call[] = { 1, pipe_fds[1], (uintptr_t)pipe_call };
    kyoto_spawn(read_call, 2);
    kyoto_spawn(write_call, 2);
    kyoto_drain(0);
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    return __atomic_load_n(&received, __ATOMIC_ACQUIRE) == 42 ? 0 : 4;
}
