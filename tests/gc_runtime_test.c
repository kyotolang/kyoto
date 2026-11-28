#include <stddef.h>
#include <stdint.h>

void gc_init(void *top);
void *gc_alloc(size_t size);
size_t gc_reclaimed_count(void);

int main(void)
{
    uintptr_t top;
    gc_init((void *)((uintptr_t)&top + 1024));
    for (int i = 0; i < 512; i++)
    {
        if (!gc_alloc(64))
            return 1;
    }
    return gc_reclaimed_count() > 0 ? 0 : 2;
}
