#include <stddef.h>
#include <stdint.h>

// Bootstrap collector for single-threaded Linux x86-64 Kyoto programs.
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
static size_t allocations;
static size_t reclaimed;
extern uintptr_t *__kyoto_global_roots_start[] __attribute__((weak));
extern uintptr_t *__kyoto_global_roots_end[] __attribute__((weak));

static void runtime_error(const char *message, size_t length)
{
    register long write_number __asm__("rax") = 1;
    register long fd __asm__("rdi") = 2;
    register const char *data __asm__("rsi") = message;
    register long byte_count __asm__("rdx") = (long)length;
    __asm__ volatile("syscall" : "+a"(write_number) : "D"(fd), "S"(data), "d"(byte_count)
                     : "rcx", "r11", "memory");
    register long number __asm__("rax") = 60;
    register long status __asm__("rdi") = 1;
    __asm__ volatile("syscall" : "+a"(number) : "D"(status) : "rcx", "r11", "memory");
    __builtin_unreachable();
}

static void out_of_memory(void)
{
    static const char message[] = "Kyoto: out of memory\n";
    runtime_error(message, sizeof(message) - 1);
}

static void invalid_array(void)
{
    static const char message[] = "Kyoto: invalid array size or index\n";
    runtime_error(message, sizeof(message) - 1);
}

static void invalid_union(void)
{
    static const char message[] = "Kyoto: wrong union variant\n";
    runtime_error(message, sizeof(message) - 1);
}

static void *map_pages(size_t size)
{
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
}

static void unmap_pages(void *address, size_t size)
{
    register long number __asm__("rax") = 11;
    __asm__ volatile("syscall" : "+a"(number) : "D"(address), "S"((long)size)
                     : "rcx", "r11", "memory");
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

void gc_init(void *top) { stack_top = (uintptr_t)top; }

void gc_collect(void)
{
    if (__kyoto_global_roots_start && __kyoto_global_roots_end)
        for (uintptr_t **root = __kyoto_global_roots_start; root < __kyoto_global_roots_end; root++)
            mark(**root);
    uintptr_t bottom = 0;
    uintptr_t start = (uintptr_t)&bottom;
    for (uintptr_t p = start; p + sizeof(uintptr_t) <= stack_top; p += sizeof(uintptr_t))
        mark(*(uintptr_t *)p);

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
}

size_t gc_reclaimed_count(void) { return reclaimed; }

void *gc_alloc(size_t size)
{
    if (++allocations >= 64)
    {
        gc_collect();
        allocations = 0;
    }
    if (size > (size_t)-1 - offsetof(struct object, data))
        out_of_memory();
    struct object *item = map_pages(offsetof(struct object, data) + (size ? size : 1));
    if (!item)
        out_of_memory();
    item->next = objects;
    item->size = size ? size : 1;
    item->marked = 0;
    objects = item;
    return item->data;
}

void *gc_clone(const void *source, size_t size)
{
    unsigned char *copy = gc_alloc(size);
    const unsigned char *bytes = source;
    for (size_t i = 0; i < size; i++)
        copy[i] = bytes[i];
    return copy;
}

void *gc_array_new(int64_t length)
{
    if (length < 0 || (uint64_t)length > (SIZE_MAX - sizeof(uint64_t)) / sizeof(uint64_t))
        invalid_array();
    uint64_t *array = gc_alloc(sizeof(uint64_t) * ((size_t)length + 1));
    array[0] = (uint64_t)length;
    return array;
}

void *gc_array_at(void *array, int64_t index)
{
    if (!array || index < 0 || (uint64_t)index >= ((uint64_t *)array)[0])
        invalid_array();
    return (uint64_t *)array + index + 1;
}

void *gc_union_new(int64_t tag, uintptr_t payload)
{
    uintptr_t *value = gc_alloc(2 * sizeof(uintptr_t));
    value[0] = (uintptr_t)tag;
    value[1] = payload;
    return value;
}

uintptr_t gc_union_get(const void *value, int64_t tag)
{
    if (!value || ((const uintptr_t *)value)[0] != (uintptr_t)tag)
        invalid_union();
    return ((const uintptr_t *)value)[1];
}
