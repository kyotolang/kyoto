#include <stddef.h>
#include <stdint.h>

void gc_init(void *top);
void *gc_alloc(size_t size);
size_t gc_reclaimed_count(void);
void kyoto_spawn(const uintptr_t *arguments, size_t count);
int64_t kyoto_drain(int64_t status);

static int ready, finish;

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
        __asm__ volatile("pause");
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
    kyoto_spawn(call, 0);
    kyoto_spawn(call, 0);
    // Both workers must start while main is active, without polling the runtime.
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != 2)
        __asm__ volatile("pause");
    __atomic_store_n(&finish, 1, __ATOMIC_RELEASE);
    return (int)kyoto_drain(0);
}
