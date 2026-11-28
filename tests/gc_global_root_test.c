#include <stddef.h>
#include <stdint.h>

void gc_init(void *top);
void gc_collect(void);
void *gc_alloc(size_t size);
size_t gc_reclaimed_count(void);

void *global_root;

__asm__(".section .data.kyoto_roots,\"aw\"\n"
        ".globl __kyoto_global_roots_start\n"
        "__kyoto_global_roots_start:\n"
        ".quad global_root\n"
        ".globl __kyoto_global_roots_end\n"
        "__kyoto_global_roots_end:\n"
        ".previous\n");

int main(void)
{
    gc_init(NULL); // Deliberately exclude the stack: only the global root may retain this object.
    global_root = gc_alloc(32);
    gc_collect();
    if (gc_reclaimed_count() != 0)
        return 1;
    global_root = NULL;
    gc_collect();
    return gc_reclaimed_count() == 1 ? 0 : 2;
}
